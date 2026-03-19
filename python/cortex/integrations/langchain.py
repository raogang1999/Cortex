"""Cortex LangChain integration — CortexTool(BaseTool) + create_cortex_tools()

使用示例：
    from cortex import CortexClient
    from cortex.integrations.langchain import create_cortex_tools
    import cortex_py

    cfg = cortex_py.RuntimeConfig()
    client = CortexClient(cfg)
    client.runtime.register_agent("coder", cortex_py.AgentQuota())

    tools = create_cortex_tools(client, "coder", [
        {"name": "python", "command": "/usr/bin/python3",
         "description": "Execute Python code in isolated container"},
    ], workspace_path="/home/user/project")

    # tools 可直接传给 LangChain AgentExecutor
"""

from __future__ import annotations

import asyncio
from typing import TYPE_CHECKING

from pydantic import Field

try:
    from langchain_core.tools import BaseTool
except ImportError as e:
    raise ImportError(
        "langchain-core is required for Cortex LangChain integration. "
        "Install it with: pip install langchain-core"
    ) from e

if TYPE_CHECKING:
    from cortex.sdk import CortexClient


class CortexTool(BaseTool):
    """LangChain Tool backed by Cortex isolated execution.

    每次工具调用走完整 Cortex 管道：
        ACL → Admission → Conflict → Cell Container → Result

    容器内通过 bind mount 访问宿主机 python 环境（只读），
    工作目录以读写方式挂载到容器 /workspace。
    """

    name: str
    description: str
    cortex_client: object = Field(exclude=True)   # CortexClient，避免 pydantic 序列化
    agent_id: str
    command: str
    timeout_ms: int = 30000
    cell_config: object = Field(default=None, exclude=True)  # CellConfig

    class Config:
        arbitrary_types_allowed = True

    def _run(self, query: str) -> str:
        """同步入口 — LangChain AgentExecutor 默认调用此方法"""
        loop = asyncio.new_event_loop()
        try:
            return loop.run_until_complete(self._arun(query))
        finally:
            loop.close()

    async def _arun(self, query: str) -> str:
        """异步执行 — 通过 CortexClient.send() 路由到 C++ exec_tool"""
        result = await self.cortex_client.send(
            type="tool",
            agent_id=self.agent_id,
            tool_name=self.name,
            command=self.command,
            args=["-c", query],
            timeout_ms=self.timeout_ms,
            cell_config=self.cell_config,
        )
        if result["success"]:
            return result["stdout"]
        elif result["oom"]:
            return "[OOM] 工具执行超出内存限制"
        elif result["timeout"]:
            return "[TIMEOUT] 工具执行超时"
        else:
            return f"[ERROR] exit={result['exit_code']}\n{result['stderr']}"


def create_cortex_tools(
    client: "CortexClient",
    agent_id: str,
    tools_config: list[dict],
    workspace_path: str | None = None,
) -> list[CortexTool]:
    """批量创建 CortexTool 并注册到 Cortex Runtime.

    Args:
        client: 已初始化的 CortexClient（agent 需已注册）
        agent_id: 绑定的 Agent ID
        tools_config: 工具配置列表，每项包含：
            - name: 工具名（必填）
            - command: 可执行文件路径（必填），如 "/usr/bin/python3"
            - description: 工具描述（可选）
            - timeout_ms: 超时毫秒数（可选，默认 30000）
        workspace_path: 宿主机工作目录，以读写方式挂载到容器 /workspace。
            None 表示不挂载工作目录。

    Returns:
        CortexTool 列表，可直接传给 LangChain AgentExecutor

    Example:
        tools = create_cortex_tools(client, "coder", [
            {"name": "python", "command": "/usr/bin/python3",
             "description": "Execute Python code"},
            {"name": "bash", "command": "/bin/bash",
             "description": "Execute shell commands"},
        ], workspace_path="/home/user/project")
    """
    import cortex_py

    # 构建 CellConfig（如果指定了工作区，挂载到容器 /workspace）
    cell_config = cortex_py.CellConfig().memory_mb(64).max_pids(32)
    if workspace_path:
        cell_config.mount(workspace_path, "/workspace", False)

    result = []
    for cfg in tools_config:
        name = cfg["name"]
        command = cfg["command"]

        # 注册工具到 C++ Runtime
        client.register_tool(name, command)
        client.grant(agent_id, name)

        tool = CortexTool(
            name=name,
            description=cfg.get("description", f"Run {name} in isolated container"),
            cortex_client=client,
            agent_id=agent_id,
            command=command,
            timeout_ms=cfg.get("timeout_ms", 30000),
            cell_config=cfg.get("cell_config", cell_config),
        )
        result.append(tool)

    return result
