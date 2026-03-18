"""Cortex Python SDK — CortexClient

设计原则：
  - 统一入口：所有操作通过 CortexClient
  - 同步 + 异步双接口：同步方法直接调用 C++，async 方法用 run_in_executor
  - 类型路由：send(type="tool") → C++ 层, send(type="llm") → Python 层
"""

import asyncio
import functools
from concurrent.futures import ThreadPoolExecutor
from typing import Optional

import cortex_py


class CortexClient:
    """Cortex 运行时客户端 — Python 侧统一入口"""

    def __init__(self, config: Optional[cortex_py.RuntimeConfig] = None,
                 executor: Optional[ThreadPoolExecutor] = None):
        self._runtime = cortex_py.Runtime(config or cortex_py.RuntimeConfig())
        self._executor = executor or ThreadPoolExecutor(
            max_workers=4, thread_name_prefix="cortex")

    # ── 同步 API（直接委托给 C++） ──

    def register_tool(self, name: str, command: str,
                      concurrency: cortex_py.ToolConcurrency
                      = cortex_py.ToolConcurrency.Shared) -> None:
        td = cortex_py.ToolDescriptor(name, command, concurrency)
        self._runtime.register_tool(td)

    def unregister_tool(self, name: str) -> None:
        self._runtime.unregister_tool(name)

    def grant(self, agent_id: str, tool_name: str) -> None:
        self._runtime.grant_tool(agent_id, tool_name)

    def revoke(self, agent_id: str, tool_name: str) -> None:
        self._runtime.revoke_tool(agent_id, tool_name)

    def check_access(self, agent_id: str, tool_name: str) -> bool:
        return self._runtime.check_tool_access(agent_id, tool_name)

    def list_tools(self, agent_id: str) -> list[str]:
        return self._runtime.list_tools(agent_id)

    # ── 异步 API（run_in_executor 桥接） ──

    async def register_tool_async(self, name: str, command: str,
                                  concurrency: cortex_py.ToolConcurrency
                                  = cortex_py.ToolConcurrency.Shared) -> None:
        loop = asyncio.get_running_loop()
        await loop.run_in_executor(
            self._executor,
            functools.partial(self.register_tool, name, command, concurrency))

    async def unregister_tool_async(self, name: str) -> None:
        loop = asyncio.get_running_loop()
        await loop.run_in_executor(self._executor, self.unregister_tool, name)

    async def grant_async(self, agent_id: str, tool_name: str) -> None:
        loop = asyncio.get_running_loop()
        await loop.run_in_executor(
            self._executor,
            functools.partial(self.grant, agent_id, tool_name))

    async def revoke_async(self, agent_id: str, tool_name: str) -> None:
        loop = asyncio.get_running_loop()
        await loop.run_in_executor(
            self._executor,
            functools.partial(self.revoke, agent_id, tool_name))

    async def check_access_async(self, agent_id: str,
                                 tool_name: str) -> bool:
        loop = asyncio.get_running_loop()
        return await loop.run_in_executor(
            self._executor,
            functools.partial(self.check_access, agent_id, tool_name))

    async def list_tools_async(self, agent_id: str) -> list[str]:
        loop = asyncio.get_running_loop()
        return await loop.run_in_executor(
            self._executor, self.list_tools, agent_id)

    # ── send() 统一路由（Phase 3+ 扩展） ──

    async def send(self, *, type: str, agent_id: str, **kwargs):
        """统一入口 — 按 type 路由到不同处理器

        type="tool"  → C++ 层执行（Phase 3 实现）
        type="llm"   → Python 层直接调用（不穿越 C++）
        type="state" → Python 层处理
        """
        if type == "tool":
            # Phase 3 实现: exec_tool via C++
            raise NotImplementedError(
                "Tool execution via send() will be available in Phase 3")
        elif type == "llm":
            # LLM 调用留在 Python 层，C++ 只管配额
            raise NotImplementedError(
                "LLM routing via send() will be available in Phase 3")
        elif type == "state":
            raise NotImplementedError(
                "State management via send() will be available in Phase 4")
        else:
            raise ValueError(f"Unknown message type: {type}")

    # ── 生命周期 ──

    def shutdown(self):
        self._executor.shutdown(wait=True)

    @property
    def runtime(self) -> cortex_py.Runtime:
        return self._runtime

    def __repr__(self) -> str:
        return "<CortexClient>"
