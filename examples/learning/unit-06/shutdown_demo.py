#!/usr/bin/env python3
"""Unit 6 示例 3: 优雅停机 — shutdown + drain

演示 Runtime.shutdown() 如何阻止新请求并等待活跃工具完成。
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py
from datetime import timedelta

def main():
    rt = cortex_py.Runtime()
    rt.register_agent("coder")
    print(f"Running: {rt.is_running()}")

    # 正常操作
    rt.acquire_slot("coder", cortex_py.ResourceType.Tool)
    rt.release_slot("coder", cortex_py.ResourceType.Tool)
    print("Normal acquire/release: OK")

    # 停机
    print("Shutting down (drain_timeout=2s)...")
    rt.shutdown(timedelta(seconds=2))
    print(f"Running: {rt.is_running()}")

    # 停机后尝试操作
    try:
        rt.acquire_slot("coder", cortex_py.ResourceType.Tool)
    except cortex_py.CortexError as e:
        print(f"After shutdown: {e}")

    print("Done!")

if __name__ == "__main__":
    main()
