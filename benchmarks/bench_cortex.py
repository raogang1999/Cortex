#!/usr/bin/env python3
"""Cortex Python Benchmark — 准入控制开销 & Cortex vs subprocess 对比

运行方式（需要 root 权限执行容器相关 benchmark）：
  cd build/linux-gcc-debug
  sudo python3 ../../benchmarks/bench_cortex.py

非 root 可运行 B1-B3（纯管理层 benchmark）。
"""

import os
import sys
import time
import statistics
import subprocess
import threading

# 将 binding .so 所在路径加入 sys.path
_script_dir = os.path.dirname(os.path.abspath(__file__))
_build_python = os.path.join(_script_dir, "..", "build", "linux-gcc-debug", "python")
if os.path.isdir(_build_python):
    sys.path.insert(0, _build_python)

# 也尝试 CWD/python（从 build 目录运行时）
_cwd_python = os.path.join(os.getcwd(), "python")
if os.path.isdir(_cwd_python):
    sys.path.insert(0, _cwd_python)

import cortex_py as cortex


def bench(name: str, fn, iterations: int = 1000) -> dict:
    """运行 benchmark 并返回统计数据（单位 us）。"""
    samples = []
    for _ in range(iterations):
        t0 = time.perf_counter_ns()
        fn()
        t1 = time.perf_counter_ns()
        samples.append((t1 - t0) / 1000.0)  # ns → us

    samples.sort()
    result = {
        "name": name,
        "n": len(samples),
        "avg": statistics.mean(samples),
        "median": statistics.median(samples),
        "p95": samples[int(len(samples) * 0.95)],
        "p99": samples[int(len(samples) * 0.99)],
        "min": samples[0],
        "max": samples[-1],
        "stddev": statistics.stdev(samples) if len(samples) > 1 else 0,
    }
    return result


def print_result(r: dict):
    print(f"  {r['name']:<45s}  N={r['n']:<5d}  avg={r['avg']:>8.1f}  "
          f"med={r['median']:>8.1f}  p95={r['p95']:>8.1f}  "
          f"p99={r['p99']:>8.1f}  min={r['min']:>8.1f}  max={r['max']:>8.1f}  (us)")


def markdown_row(r: dict) -> str:
    return (f"| {r['name']:<43s} | {r['n']:>5d} | {r['avg']:>8.1f} | "
            f"{r['median']:>8.1f} | {r['p95']:>8.1f} | {r['p99']:>8.1f} | "
            f"{r['min']:>8.1f} | {r['max']:>8.1f} |")


# ==============================================================
# B1. Python binding 调用开销 — Registry check_access
# ==============================================================

def bench_binding_overhead():
    """测量 Python → pybind11 → C++ → 返回 的调用开销。"""
    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = 2
    cfg.global_tool_limit = 8
    rt = cortex.Runtime(cfg)

    td = cortex.ToolDescriptor()
    td.name = "bench_tool"
    td.command_template = "/bin/true"
    td.concurrency = cortex.ToolConcurrency.Shared
    rt.register_tool(td)
    rt.register_agent("ag", cortex.AgentQuota())
    rt.grant_tool("ag", "bench_tool")

    return bench("B1. binding check_access", lambda: rt.check_tool_access("ag", "bench_tool"), 10000)


# ==============================================================
# B2. Python binding — acquire/release 开销
# ==============================================================

def bench_binding_admission():
    """测量 Python 侧 acquire_slot + release_slot 往返开销。"""
    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = 2
    cfg.global_tool_limit = 16
    rt = cortex.Runtime(cfg)
    rt.register_agent("ag", cortex.AgentQuota())

    def acq_rel():
        rt.acquire_slot("ag", cortex.ResourceType.Tool)
        rt.release_slot("ag", cortex.ResourceType.Tool)

    return bench("B2. binding acquire+release", acq_rel, 5000)


# ==============================================================
# B3. Python — get_metrics snapshot 开销
# ==============================================================

def bench_binding_metrics():
    """测量 Python 调用 get_metrics() 的开销。"""
    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = 2
    rt = cortex.Runtime(cfg)

    return bench("B3. binding get_metrics", lambda: rt.get_metrics(), 10000)


# ==============================================================
# B4. Python 多线程 admission 并发
# ==============================================================

def bench_threaded_admission(num_threads: int, calls_per_thread: int):
    """多线程 acquire/release 衡量 GIL 释放后的并发能力。"""
    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = num_threads * 2
    cfg.global_tool_limit = num_threads * 8
    rt = cortex.Runtime(cfg)

    for i in range(num_threads):
        rt.register_agent(f"ag_{i}", cortex.AgentQuota())

    all_samples = []
    samples_lock = threading.Lock()

    def worker(agent_id: str):
        local = []
        for _ in range(calls_per_thread):
            t0 = time.perf_counter_ns()
            rt.acquire_slot(agent_id, cortex.ResourceType.Tool)
            rt.release_slot(agent_id, cortex.ResourceType.Tool)
            t1 = time.perf_counter_ns()
            local.append((t1 - t0) / 1000.0)
        with samples_lock:
            all_samples.extend(local)

    threads = []
    for i in range(num_threads):
        t = threading.Thread(target=worker, args=(f"ag_{i}",))
        threads.append(t)

    t_start = time.perf_counter()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    t_end = time.perf_counter()

    all_samples.sort()
    total_ops = num_threads * calls_per_thread
    elapsed_ms = (t_end - t_start) * 1000

    return {
        "name": f"B4. threaded admission {num_threads}t×{calls_per_thread}",
        "n": len(all_samples),
        "avg": statistics.mean(all_samples),
        "median": statistics.median(all_samples),
        "p95": all_samples[int(len(all_samples) * 0.95)],
        "p99": all_samples[int(len(all_samples) * 0.99)],
        "min": all_samples[0],
        "max": all_samples[-1],
        "stddev": statistics.stdev(all_samples) if len(all_samples) > 1 else 0,
        "total_ms": elapsed_ms,
        "throughput": total_ops / (elapsed_ms / 1000),
    }


# ==============================================================
# B5. Cortex exec_tool vs subprocess 对比
# ==============================================================

def bench_subprocess_baseline(iterations: int):
    """subprocess.run('/bin/true') 延迟基准线。"""
    samples = []
    for _ in range(iterations):
        t0 = time.perf_counter_ns()
        subprocess.run(["/bin/true"], capture_output=True, check=False)
        t1 = time.perf_counter_ns()
        samples.append((t1 - t0) / 1000.0)

    samples.sort()
    return {
        "name": "B5a. subprocess /bin/true",
        "n": len(samples),
        "avg": statistics.mean(samples),
        "median": statistics.median(samples),
        "p95": samples[int(len(samples) * 0.95)],
        "p99": samples[int(len(samples) * 0.99)],
        "min": samples[0],
        "max": samples[-1],
        "stddev": statistics.stdev(samples) if len(samples) > 1 else 0,
    }


def bench_cortex_exec(iterations: int):
    """Cortex exec_tool('/bin/true') 延迟（需要 root）。"""
    cfg = cortex.RuntimeConfig()
    cfg.thread_pool_size = 4
    cfg.global_tool_limit = 16
    rt = cortex.Runtime(cfg)

    td = cortex.ToolDescriptor()
    td.name = "true"
    td.command_template = "/bin/true"
    td.concurrency = cortex.ToolConcurrency.Shared
    rt.register_tool(td)
    rt.register_agent("ag", cortex.AgentQuota())
    rt.grant_tool("ag", "true")

    req = cortex.ToolRequest()
    req.agent_id = "ag"
    req.tool_name = "true"
    req.command = "/bin/true"
    req.timeout_ms = 10000

    # Warmup
    for _ in range(3):
        rt.exec_tool(req)

    samples = []
    for _ in range(iterations):
        t0 = time.perf_counter_ns()
        r = rt.exec_tool(req)
        t1 = time.perf_counter_ns()
        samples.append((t1 - t0) / 1000.0)

    samples.sort()
    return {
        "name": "B5b. cortex exec_tool /bin/true",
        "n": len(samples),
        "avg": statistics.mean(samples),
        "median": statistics.median(samples),
        "p95": samples[int(len(samples) * 0.95)],
        "p99": samples[int(len(samples) * 0.99)],
        "min": samples[0],
        "max": samples[-1],
        "stddev": statistics.stdev(samples) if len(samples) > 1 else 0,
    }


# ==============================================================
# main
# ==============================================================

def main():
    print("=" * 60)
    print("  Cortex Python Benchmark Suite")
    print("=" * 60)
    print()

    is_root = os.getuid() == 0
    results = []

    # ---- B1: Binding 调用开销 ----
    print("[B1] Binding check_access overhead")
    r1 = bench_binding_overhead()
    print_result(r1)
    results.append(r1)
    print()

    # ---- B2: Binding admission ----
    print("[B2] Binding acquire/release overhead")
    r2 = bench_binding_admission()
    print_result(r2)
    results.append(r2)
    print()

    # ---- B3: Binding metrics ----
    print("[B3] Binding get_metrics overhead")
    r3 = bench_binding_metrics()
    print_result(r3)
    results.append(r3)
    print()

    # ---- B4: 多线程 admission ----
    print("[B4] Threaded Admission")
    r4a = bench_threaded_admission(4, 1000)
    print_result(r4a)
    print(f"    throughput: {r4a['throughput']:.0f} ops/sec in {r4a['total_ms']:.0f} ms")
    results.append(r4a)

    r4b = bench_threaded_admission(10, 500)
    print_result(r4b)
    print(f"    throughput: {r4b['throughput']:.0f} ops/sec in {r4b['total_ms']:.0f} ms")
    results.append(r4b)
    print()

    # ---- B5: Cortex vs subprocess（需要 root）----
    if not is_root:
        print("[B5] Skipped — requires root (run with sudo)")
    else:
        print("[B5] Cortex exec_tool vs subprocess")
        r5a = bench_subprocess_baseline(50)
        print_result(r5a)
        results.append(r5a)

        r5b = bench_cortex_exec(50)
        print_result(r5b)
        results.append(r5b)

        overhead_pct = ((r5b["avg"] - r5a["avg"]) / r5a["avg"]) * 100
        print(f"    Cortex overhead vs subprocess: {overhead_pct:+.1f}%")
    print()

    # ---- 汇总表 ----
    print("=" * 60)
    print("  Summary Table (Markdown)")
    print("=" * 60)
    print()
    print("| Benchmark                                   |     N |  avg(us) |  med(us) |  p95(us) |  p99(us) |  min(us) |  max(us) |")
    print("|:--------------------------------------------|------:|---------:|---------:|---------:|---------:|---------:|---------:|")
    for r in results:
        print(markdown_row(r))
    print()


if __name__ == "__main__":
    main()
