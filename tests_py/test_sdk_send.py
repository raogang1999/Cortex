"""tests_py/test_sdk_send.py — send() 三条路由集成测试

type="tool" 需要 root（Cell 容器），用 skipUnlessRoot 标记。
type="llm" 和 type="state" 不需要 root。
"""

import asyncio
import os

import pytest

import cortex_py
from cortex.sdk import CortexClient


def is_root() -> bool:
    return os.geteuid() == 0


requires_root = pytest.mark.skipif(not is_root(), reason="requires root for Cell containers")


@pytest.fixture
def client():
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 4
    cfg.global_llm_limit = 2
    c = CortexClient(cfg)
    c.runtime.register_agent("bot", cortex_py.AgentQuota(
        max_concurrent_tools=2, max_concurrent_llm=1))
    yield c
    c.shutdown()


# ── send(type="state") ──

class TestSendState:
    def test_registered_agent(self, client):
        result = asyncio.run(client.send(type="state", agent_id="bot"))
        assert result["agent_id"] == "bot"
        assert result["status"] == "Registered"
        assert result["total_tool_calls"] == 0

    def test_unknown_agent(self, client):
        result = asyncio.run(client.send(type="state", agent_id="ghost"))
        assert "error" in result

    def test_unknown_type_raises(self, client):
        with pytest.raises(ValueError, match="Unknown message type"):
            asyncio.run(client.send(type="invalid", agent_id="bot"))


# ── send(type="llm") ──

class TestSendLLM:
    def test_acquire_and_release(self, client):
        async def run():
            slot = await client.send(type="llm", agent_id="bot",
                                     action="acquire", timeout_ms=1000)
            assert slot["acquired"] is True
            rel = await client.send(type="llm", agent_id="bot",
                                    action="release")
            assert rel["released"] is True
        asyncio.run(run())

    def test_quota_exhausted(self, client):
        """超出 per-agent LLM 配额（max=1）时第二个 acquire 应超时"""
        async def run():
            # 占满配额
            slot1 = await client.send(type="llm", agent_id="bot",
                                      action="acquire", timeout_ms=1000)
            assert slot1["acquired"] is True
            # 再请求应超时
            slot2 = await client.send(type="llm", agent_id="bot",
                                      action="acquire", timeout_ms=200)
            assert slot2["acquired"] is False
            # 释放
            await client.send(type="llm", agent_id="bot", action="release")
        asyncio.run(run())

    def test_unknown_action_raises(self, client):
        with pytest.raises(ValueError, match="Unknown llm action"):
            asyncio.run(client.send(type="llm", agent_id="bot",
                                    action="invalid"))


# ── send(type="tool") ──

class TestSendTool:
    @requires_root
    def test_echo_tool(self, client):
        client.register_tool("echo", "/bin/echo")
        client.grant("bot", "echo")

        async def run():
            return await client.send(
                type="tool", agent_id="bot",
                tool_name="echo", command="/bin/echo",
                args=["hello"])
        result = asyncio.run(run())
        assert result["success"] is True
        assert "hello" in result["stdout"]
        assert result["exit_code"] == 0

    @requires_root
    def test_tool_exit_nonzero(self, client):
        client.register_tool("false_cmd", "/bin/false")
        client.grant("bot", "false_cmd")

        async def run():
            return await client.send(
                type="tool", agent_id="bot",
                tool_name="false_cmd", command="/bin/false")
        result = asyncio.run(run())
        assert result["success"] is False
        assert result["exit_code"] != 0

    @requires_root
    def test_acl_denied(self, client):
        """未授权工具调用应抛出 AccessDeniedError"""
        client.register_tool("secret", "/bin/echo")
        # 故意不 grant

        async def run():
            return await client.send(
                type="tool", agent_id="bot",
                tool_name="secret", command="/bin/echo")
        with pytest.raises(cortex_py.AccessDeniedError):
            asyncio.run(run())
