"""Cortex Python SDK — CortexClient

设计原则：
  - 统一入口：所有操作通过 CortexClient
  - 同步 + 异步双接口：同步方法直接调用 C++，async 方法用 run_in_executor
  - 类型路由：send(type="tool") → C++ 层, send(type="llm") → Python 层
"""

import asyncio
import datetime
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

    # ── send() 统一路由 ──

    async def send(self, *, type: str, agent_id: str, **kwargs):
        """统一入口 — 按 type 路由到不同处理器

        type="tool"    → C++ exec_tool()（需要 root，Cell 容器执行）
        type="llm"     → C++ acquire/release 配额，实际调用留给调用者
        type="storage" → C++ StorageProxy（Engram 语义存取）
        type="state"   → C++ get_agent_state()
        """
        if type == "tool":
            return await self._exec_tool(agent_id, **kwargs)
        elif type == "llm":
            return await self._manage_llm_slot(agent_id, **kwargs)
        elif type == "storage":
            return await self._storage_op(agent_id, **kwargs)
        elif type == "state":
            return self._get_state(agent_id)
        else:
            raise ValueError(f"Unknown message type: {type}")

    async def _exec_tool(self, agent_id: str, *,
                         tool_name: str,
                         command: str,
                         args: list[str] | None = None,
                         timeout_ms: int = 30000,
                         cell_config=None) -> dict:
        """工具执行 — 委托给 C++ exec_tool()，在 Cell 容器中隔离运行"""
        req = cortex_py.ToolRequest(
            agent_id=agent_id,
            tool_name=tool_name,
            command=command,
            args=args or [],
            timeout_ms=timeout_ms,
        )
        if cell_config is not None:
            req.cell_config = cell_config
        loop = asyncio.get_running_loop()
        result = await loop.run_in_executor(
            self._executor,
            self._runtime.exec_tool,
            req,
        )
        return {
            "exit_code": result.exit_code,
            "stdout": result.stdout_data,
            "stderr": result.stderr_data,
            "success": result.success(),
            "oom": result.oom(),
            "timeout": result.timeout(),
        }

    async def _manage_llm_slot(self, agent_id: str, *,
                               action: str = "acquire",
                               timeout_ms: int = 5000) -> dict:
        """LLM 配额管理 — C++ 只管 acquire/release，实际调用留给调用者"""
        loop = asyncio.get_running_loop()
        if action == "acquire":
            acquired = await loop.run_in_executor(
                self._executor,
                lambda: self._runtime.acquire_slot(
                    agent_id,
                    cortex_py.ResourceType.LLM,
                    datetime.timedelta(milliseconds=timeout_ms),
                ),
            )
            return {"acquired": acquired}
        elif action == "release":
            await loop.run_in_executor(
                self._executor,
                lambda: self._runtime.release_slot(
                    agent_id, cortex_py.ResourceType.LLM),
            )
            return {"released": True}
        else:
            raise ValueError(f"Unknown llm action: {action}")

    def _get_state(self, agent_id: str) -> dict:
        """查询 Agent 状态"""
        state = self._runtime.get_agent_state(agent_id)
        if state is None:
            return {"error": f"agent '{agent_id}' not found"}
        return {
            "agent_id": state.agent_id,
            "status": state.status.name,
            "total_tool_calls": state.total_tool_calls,
            "total_tool_time_us": state.total_tool_time_us,
        }

    # ── 存储操作（Phase 6 — Engram） ──

    async def _storage_op(self, agent_id: str, *,
                          action: str, **kwargs) -> dict:
        """存储路由 — 按 action 分发到不同操作

        action="ingest"  → 写入文件
        action="query"   → 语义搜索
        action="get"     → 获取文件内容
        action="remove"  → 删除文件
        """
        if action == "ingest":
            return await self._storage_ingest(agent_id, **kwargs)
        elif action == "query":
            return await self._storage_query(agent_id, **kwargs)
        elif action == "get":
            return await self._storage_get(agent_id, **kwargs)
        elif action == "remove":
            return await self._storage_remove(agent_id, **kwargs)
        else:
            raise ValueError(f"Unknown storage action: {action}")

    async def _storage_ingest(self, agent_id: str, *,
                              id: str,
                              path: str,
                              content: bytes,
                              embedding: list[float] | None = None,
                              file_type: str = "") -> dict:
        """文件写入 — 通过 C++ StorageProxy"""
        loop = asyncio.get_running_loop()
        if embedding is not None:
            await loop.run_in_executor(
                self._executor,
                lambda: self._runtime.storage_ingest_with_vector(
                    agent_id, id, path, content, embedding, file_type),
            )
        else:
            await loop.run_in_executor(
                self._executor,
                lambda: self._runtime.storage_ingest(
                    agent_id, id, path, content, file_type),
            )
        return {"ingested": True, "id": id}

    async def _storage_query(self, agent_id: str, *,
                             query_vec: list[float],
                             k: int = 10) -> dict:
        """语义搜索 — 通过 C++ StorageProxy"""
        loop = asyncio.get_running_loop()
        hits = await loop.run_in_executor(
            self._executor,
            lambda: self._runtime.storage_query(agent_id, query_vec, k),
        )
        return {
            "hits": [
                {"id": h.id, "score": h.score,
                 "path": h.path, "summary": h.summary}
                for h in hits
            ]
        }

    async def _storage_get(self, agent_id: str, *,
                           id: str) -> dict:
        """获取文件内容 — 通过 C++ StorageProxy"""
        loop = asyncio.get_running_loop()
        data = await loop.run_in_executor(
            self._executor,
            lambda: self._runtime.storage_get(agent_id, id),
        )
        return {"id": id, "content": data}

    async def _storage_remove(self, agent_id: str, *,
                              id: str) -> dict:
        """删除文件 — 通过 C++ StorageProxy"""
        loop = asyncio.get_running_loop()
        await loop.run_in_executor(
            self._executor,
            lambda: self._runtime.storage_remove(agent_id, id),
        )
        return {"removed": True, "id": id}

    # ── 生命周期 ──

    def shutdown(self):
        self._executor.shutdown(wait=True)

    @property
    def runtime(self) -> cortex_py.Runtime:
        return self._runtime

    def __repr__(self) -> str:
        return "<CortexClient>"
