#!/usr/bin/env python3
"""Unit 4 示例 2: 多 Agent 并发准入 — 生产者-消费者模式

演示:
  1. 多个 Agent 通过 condition_variable 排队等待 slot
  2. Release 会唤醒等待者
  3. 全局限制下的公平调度
"""
import sys, os, threading, time
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py
from datetime import timedelta

def agent_worker(rt, agent_id, tool_count, results):
    """模拟 Agent 执行若干个 tool slot 获取-释放周期"""
    for i in range(tool_count):
        ok = rt.acquire_slot(agent_id, cortex_py.ResourceType.Tool,
                             timedelta(seconds=2))
        if ok:
            results.append(f"{agent_id} acquired slot {i}")
            time.sleep(0.02)  # 模拟工作
            rt.release_slot(agent_id, cortex_py.ResourceType.Tool)
            results.append(f"{agent_id} released slot {i}")
        else:
            results.append(f"{agent_id} TIMEOUT slot {i}")

def main():
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 2  # 全局只允许 2 个并发
    rt = cortex_py.Runtime(cfg)

    # 注册 3 个 Agent，每个配额 2
    for name in ["alpha", "beta", "gamma"]:
        rt.register_agent(name, cortex_py.AgentQuota(2, 1, 0))

    results = []
    threads = []
    for name in ["alpha", "beta", "gamma"]:
        t = threading.Thread(target=agent_worker,
                             args=(rt, name, 3, results))
        threads.append(t)

    start = time.monotonic()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = time.monotonic() - start

    print(f"Completed {len(results)} ops in {elapsed:.3f}s")
    print(f"Timeout count: {sum(1 for r in results if 'TIMEOUT' in r)}")
    for r in results[:10]:
        print(f"  {r}")
    if len(results) > 10:
        print(f"  ... ({len(results) - 10} more)")

    for name in ["alpha", "beta", "gamma"]:
        rt.unregister_agent(name)

if __name__ == "__main__":
    main()
