"""tests_py/test_multi_agent.py — 多 Agent 并发 + ACL 隔离验证（不需要 root）"""

import asyncio
import os
import sys
from unittest.mock import MagicMock, AsyncMock
import unittest.mock as _mock

import pytest

# mock langchain-core / pydantic（可能未安装）
_fake_base_tool = type("BaseTool", (), {"__init_subclass__": classmethod(lambda cls, **kw: None)})
_fake_lc = _mock.MagicMock()
_fake_lc.tools.BaseTool = _fake_base_tool
sys.modules.setdefault("langchain_core", _fake_lc)
sys.modules.setdefault("langchain_core.tools", _fake_lc.tools)
sys.modules.setdefault("pydantic", _mock.MagicMock())

import cortex_py
from cortex.sdk import CortexClient
from cortex.integrations.langchain import create_cortex_tools


@pytest.fixture
def multi_client():
    """真实 CortexClient，但不执行 Cell 容器（只测试 ACL 和配额逻辑）"""
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 4
    cfg.global_llm_limit = 2
    c = CortexClient(cfg)
    c.runtime.register_agent("coder",
        cortex_py.AgentQuota(max_concurrent_tools=4, max_concurrent_llm=2, priority=2))
    c.runtime.register_agent("reviewer",
        cortex_py.AgentQuota(max_concurrent_tools=2, max_concurrent_llm=1, priority=0))
    yield c
    c.shutdown()


class TestACLIsolation:
    def test_coder_has_python(self, multi_client):
        multi_client.register_tool("python", "/usr/bin/python3")
        multi_client.grant("coder", "python")
        assert multi_client.check_access("coder", "python") is True

    def test_reviewer_no_python(self, multi_client):
        multi_client.register_tool("python2", "/usr/bin/python3")
        multi_client.grant("coder", "python2")
        # reviewer 没有被 grant
        assert multi_client.check_access("reviewer", "python2") is False

    def test_revoke_removes_access(self, multi_client):
        multi_client.register_tool("bash", "/bin/bash")
        multi_client.grant("coder", "bash")
        assert multi_client.check_access("coder", "bash") is True
        multi_client.revoke("coder", "bash")
        assert multi_client.check_access("coder", "bash") is False

    def test_list_tools_per_agent(self, multi_client):
        multi_client.register_tool("tool_a", "/bin/echo")
        multi_client.register_tool("tool_b", "/bin/echo")
        multi_client.grant("coder", "tool_a")
        multi_client.grant("reviewer", "tool_b")

        coder_tools = multi_client.list_tools("coder")
        reviewer_tools = multi_client.list_tools("reviewer")

        assert "tool_a" in coder_tools
        assert "tool_b" not in coder_tools
        assert "tool_b" in reviewer_tools
        assert "tool_a" not in reviewer_tools


class TestLLMQuota:
    def test_concurrent_llm_limit(self, multi_client):
        """全局 LLM 限制为 2，第 3 个 acquire 应超时"""
        async def run():
            # 占满全局配额
            s1 = await multi_client.send(type="llm", agent_id="coder",
                                         action="acquire", timeout_ms=500)
            s2 = await multi_client.send(type="llm", agent_id="reviewer",
                                         action="acquire", timeout_ms=500)
            assert s1["acquired"] is True
            assert s2["acquired"] is True

            # 第 3 个（全局已满）应超时
            # 注册第三个 agent
            multi_client.runtime.register_agent("extra",
                cortex_py.AgentQuota(max_concurrent_llm=1))
            s3 = await multi_client.send(type="llm", agent_id="extra",
                                         action="acquire", timeout_ms=200)
            assert s3["acquired"] is False

            # 释放
            await multi_client.send(type="llm", agent_id="coder", action="release")
            await multi_client.send(type="llm", agent_id="reviewer", action="release")

        asyncio.run(run())

    def test_per_agent_llm_limit(self, multi_client):
        """reviewer max_concurrent_llm=1，第 2 个 acquire 应超时"""
        async def run():
            s1 = await multi_client.send(type="llm", agent_id="reviewer",
                                         action="acquire", timeout_ms=500)
            assert s1["acquired"] is True
            s2 = await multi_client.send(type="llm", agent_id="reviewer",
                                         action="acquire", timeout_ms=200)
            assert s2["acquired"] is False
            await multi_client.send(type="llm", agent_id="reviewer", action="release")

        asyncio.run(run())


class TestAgentState:
    def test_state_after_registration(self, multi_client):
        result = asyncio.run(
            multi_client.send(type="state", agent_id="coder"))
        assert result["agent_id"] == "coder"
        assert result["status"] == "Registered"

    def test_state_unknown_agent(self, multi_client):
        result = asyncio.run(
            multi_client.send(type="state", agent_id="nobody"))
        assert "error" in result
