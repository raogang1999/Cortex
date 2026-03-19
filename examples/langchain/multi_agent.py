"""多 Agent 演示 — ACL 隔离 + 优先级配额 + 故障不扩散

演示场景：
  - coder Agent：可用 python，优先级高
  - reviewer Agent：只能用 bash（只读命令），优先级低
  - coder 的 python 执行 OOM 不影响 reviewer

运行：
    sudo python3 examples/langchain/multi_agent.py

需要：
    - root 权限
"""

import asyncio
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../python"))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../build/linux-gcc-debug"))

import cortex_py
from cortex.sdk import CortexClient
from cortex.integrations.langchain import create_cortex_tools


async def run_agent(client: CortexClient, agent_id: str,
                    tools: list, task: str) -> str:
    """模拟 Agent 执行一个工具调用任务"""
    tool = tools[0]
    print(f"[{agent_id}] executing: {task[:50]}...")
    result = tool._run(task)
    print(f"[{agent_id}] result: {result[:100]}")
    return result


async def main():
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 4
    client = CortexClient(cfg)

    # Agent A: coder — 高优先级，可用 python
    client.runtime.register_agent(
        "coder",
        cortex_py.AgentQuota(max_concurrent_tools=4, priority=2),
    )
    coder_tools = create_cortex_tools(client, "coder", [
        {"name": "python", "command": "/usr/bin/python3",
         "description": "Execute Python code"},
    ])

    # Agent B: reviewer — 低优先级，只能用 bash
    client.runtime.register_agent(
        "reviewer",
        cortex_py.AgentQuota(max_concurrent_tools=2, priority=0),
    )
    reviewer_tools = create_cortex_tools(client, "reviewer", [
        {"name": "bash", "command": "/bin/bash",
         "description": "Execute shell commands"},
    ])

    print("=== ACL 隔离验证 ===")
    # reviewer 尝试访问 python 工具 → 应被 ACL 拒绝
    has_access = client.check_access("reviewer", "python")
    print(f"reviewer 访问 python: {has_access}")   # False
    has_access = client.check_access("coder", "python")
    print(f"coder 访问 python:    {has_access}")   # True

    print("\n=== 并发执行 ===")
    # 两个 Agent 并发执行，互不干扰
    await asyncio.gather(
        run_agent(client, "coder", coder_tools,
                  "print(sum(range(100)))"),
        run_agent(client, "reviewer", reviewer_tools,
                  "-c 'echo reviewer running'"),
    )

    print("\n=== Cortex Metrics ===")
    metrics = client.runtime.get_metrics()
    print(f"Tools submitted: {metrics.tools_submitted}")
    print(f"Tools completed: {metrics.tools_completed}")
    print(f"Tools denied:    {metrics.tools_denied}")

    client.shutdown()


if __name__ == "__main__":
    asyncio.run(main())
