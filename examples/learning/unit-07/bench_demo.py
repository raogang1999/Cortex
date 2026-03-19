#!/usr/bin/env python3
"""Unit 7 实验 7.2 — 吞吐量 benchmark 演示

演示如何用 Python 测量 Cortex binding 调用开销，
对比管理层操作的延迟特征。

运行方式：
  cd build/linux-gcc-debug
  python3 ../../examples/learning/unit-07/bench_demo.py
"""

import os
import sys
import time
import statistics

# 添加 binding 路径
_cwd_python = os.path.join(os.getcwd(), "python")
if os.path.isdir(_cwd_python):
    sys.path.insert(0, _cwd_python)

import cortex_py as cortex


def measure(fn, iterations=1000):
    """测量函数执行时间，返回 (avg_us, med_us, samples)。"""
    samples = []
    for _ in range(iterations):
        t0 = time.perf_counter_ns()
        fn()
        t1 = time.perf_counter_ns()
        samples.append((t1 - t0) / 1000.0)
    samples.sort()
    return statistics.mean(samples), statistics.median(samples), samples


def main():
    print("=== Unit 7.2: Throughput Benchmark Demo ===\n")

    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = 2
    cfg.global_tool_limit = 8
    rt = cortex.Runtime(cfg)

    # 注册工具和 Agent
    td = cortex.ToolDescriptor()
    td.name = "bench_tool"
    td.command_template = "/bin/true"
    td.concurrency = cortex.ToolConcurrency.Shared
    rt.register_tool(td)
    rt.register_agent("demo_agent", cortex.AgentQuota())
    rt.grant_tool("demo_agent", "bench_tool")

    # 实验 1: check_access 延迟
    print("[1] check_access latency")
    avg, med, _ = measure(
        lambda: rt.check_tool_access("demo_agent", "bench_tool"), 5000)
    print(f"    avg={avg:.1f} us  median={med:.1f} us\n")

    # 实验 2: acquire + release 往返
    print("[2] acquire+release round-trip")
    def acq_rel():
        rt.acquire_slot("demo_agent", cortex.ResourceType.Tool)
        rt.release_slot("demo_agent", cortex.ResourceType.Tool)
    avg, med, _ = measure(acq_rel, 5000)
    print(f"    avg={avg:.1f} us  median={med:.1f} us\n")

    # 实验 3: get_metrics snapshot
    print("[3] get_metrics snapshot")
    avg, med, _ = measure(lambda: rt.get_metrics(), 5000)
    print(f"    avg={avg:.1f} us  median={med:.1f} us\n")

    # 实验 4: 吞吐量测量
    print("[4] Management layer throughput")
    iterations = 10000
    t0 = time.perf_counter()
    for _ in range(iterations):
        rt.check_tool_access("demo_agent", "bench_tool")
    t1 = time.perf_counter()
    elapsed_s = t1 - t0
    print(f"    {iterations} check_access calls in {elapsed_s*1000:.1f} ms")
    print(f"    throughput: {iterations/elapsed_s:.0f} ops/sec\n")

    # 显示运行时指标
    m = rt.get_metrics()
    print("[Metrics Summary]")
    print(f"    agents_registered: {m.agents_registered}")
    print(f"    tools_submitted:   {m.tools_submitted}")

    rt.shutdown()
    print("\nDone.")


if __name__ == "__main__":
    main()
