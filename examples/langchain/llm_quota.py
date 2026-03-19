"""LLM 配额演示 — 多 Agent 竞争 LLM API 并发槽位

演示场景：
  - 全局 LLM 并发限制为 2
  - 3 个 Agent 同时请求，第 3 个需要等待
  - 展示 Cortex 如何防止 LLM API 超额调用

运行：
    python3 examples/langchain/llm_quota.py

不需要 root（LLM 配额管理不涉及 Cell 容器）
"""

import asyncio
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../python"))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../build/linux-gcc-debug"))

import cortex_py
from cortex.sdk import CortexClient


async def simulate_llm_call(client: CortexClient, agent_id: str,
                             call_duration: float = 0.5) -> None:
    """模拟一次 LLM API 调用：acquire → 调用 → release"""
    t0 = time.monotonic()
    slot = await client.send(
        type="llm", agent_id=agent_id,
        action="acquire", timeout_ms=5000,
    )
    wait_ms = int((time.monotonic() - t0) * 1000)

    if not slot["acquired"]:
        print(f"[{agent_id}] quota timeout after {wait_ms}ms")
        return

    print(f"[{agent_id}] acquired slot (waited {wait_ms}ms), calling LLM...")
    try:
        await asyncio.sleep(call_duration)   # 模拟 LLM 响应时间
        print(f"[{agent_id}] LLM call done")
    finally:
        await client.send(type="llm", agent_id=agent_id, action="release")


async def main():
    cfg = cortex_py.RuntimeConfig()
    cfg.global_llm_limit = 2   # 全局最多 2 个并发 LLM 调用
    client = CortexClient(cfg)

    agents = ["agent_a", "agent_b", "agent_c"]
    for aid in agents:
        client.runtime.register_agent(
            aid,
            cortex_py.AgentQuota(max_concurrent_llm=1),
        )

    print(f"=== LLM 配额演示（全局限制 {cfg.global_llm_limit} 个并发）===\n")

    # 3 个 Agent 同时发起 LLM 调用，只有 2 个能立即获得槽位
    await asyncio.gather(*[
        simulate_llm_call(client, aid) for aid in agents
    ])

    print("\n=== Metrics ===")
    metrics = client.runtime.get_metrics()
    print(f"Admission acquired: {metrics.admission_acquired}")
    print(f"Admission timeout:  {metrics.admission_timeout}")

    client.shutdown()


if __name__ == "__main__":
    asyncio.run(main())
