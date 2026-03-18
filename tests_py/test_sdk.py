"""test_sdk.py — Python SDK (CortexClient) 测试

测试同步 + 异步 API、send() 路由。
"""

import asyncio

import pytest

import cortex_py


# 需要让 Python 找到 cortex package
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "python"))

from cortex.sdk import CortexClient


# ── 同步 API ──

class TestSyncAPI:
    def setup_method(self):
        self.client = CortexClient()

    def teardown_method(self):
        self.client.shutdown()

    def test_register_and_list(self):
        self.client.register_tool("python", "/usr/bin/python3")
        self.client.grant("coder", "python")
        assert self.client.list_tools("coder") == ["python"]

    def test_check_access(self):
        self.client.register_tool("bash", "/bin/bash")
        self.client.grant("a", "bash")
        assert self.client.check_access("a", "bash")
        assert not self.client.check_access("b", "bash")

    def test_revoke(self):
        self.client.register_tool("curl", "/usr/bin/curl")
        self.client.grant("a", "curl")
        self.client.revoke("a", "curl")
        assert not self.client.check_access("a", "curl")

    def test_unregister(self):
        self.client.register_tool("x", "/x")
        self.client.unregister_tool("x")
        with pytest.raises(cortex_py.ToolNotFoundError):
            self.client.grant("a", "x")

    def test_exclusive_tool(self):
        self.client.register_tool(
            "editor", "/usr/bin/vim",
            cortex_py.ToolConcurrency.Exclusive)
        self.client.grant("a", "editor")
        assert self.client.check_access("a", "editor")


# ── 异步 API ──

class TestAsyncAPI:
    def setup_method(self):
        self.client = CortexClient()

    def teardown_method(self):
        self.client.shutdown()

    @pytest.mark.asyncio
    async def test_register_and_list_async(self):
        await self.client.register_tool_async("python", "/usr/bin/python3")
        await self.client.grant_async("coder", "python")
        tools = await self.client.list_tools_async("coder")
        assert tools == ["python"]

    @pytest.mark.asyncio
    async def test_check_access_async(self):
        await self.client.register_tool_async("bash", "/bin/bash")
        await self.client.grant_async("a", "bash")
        assert await self.client.check_access_async("a", "bash")
        assert not await self.client.check_access_async("b", "bash")

    @pytest.mark.asyncio
    async def test_revoke_async(self):
        await self.client.register_tool_async("curl", "/usr/bin/curl")
        await self.client.grant_async("a", "curl")
        await self.client.revoke_async("a", "curl")
        assert not await self.client.check_access_async("a", "curl")

    @pytest.mark.asyncio
    async def test_concurrent_async_ops(self):
        """多个 async 操作并发执行"""
        for i in range(5):
            await self.client.register_tool_async(
                f"tool_{i}", f"/bin/tool_{i}")

        # 并发授权
        await asyncio.gather(*[
            self.client.grant_async("agent", f"tool_{i}")
            for i in range(5)
        ])

        tools = await self.client.list_tools_async("agent")
        assert len(tools) == 5


# ── send() 路由 ──

class TestSendRoute:
    def setup_method(self):
        self.client = CortexClient()

    def teardown_method(self):
        self.client.shutdown()

    @pytest.mark.asyncio
    async def test_send_tool_not_implemented(self):
        with pytest.raises(NotImplementedError, match="Phase 3"):
            await self.client.send(
                type="tool", agent_id="coder", cmd="echo hi")

    @pytest.mark.asyncio
    async def test_send_llm_not_implemented(self):
        with pytest.raises(NotImplementedError, match="Phase 3"):
            await self.client.send(
                type="llm", agent_id="coder", messages=[])

    @pytest.mark.asyncio
    async def test_send_unknown_type(self):
        with pytest.raises(ValueError, match="Unknown"):
            await self.client.send(type="invalid", agent_id="x")


# ── 生命周期 ──

class TestLifecycle:
    def test_repr(self):
        client = CortexClient()
        assert "CortexClient" in repr(client)
        client.shutdown()

    def test_runtime_property(self):
        client = CortexClient()
        assert isinstance(client.runtime, cortex_py.Runtime)
        client.shutdown()
