#!/usr/bin/env python3
"""Unit 4 示例 1: AdmissionController 基础 — Per-Agent 配额 + 全局限制

演示:
  1. 注册 Agent 并设置配额
  2. 获取/释放执行 slot
  3. 配额耗尽时超时返回 False
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py

def main():
    # 创建 Runtime，全局限制 4 tool / 2 llm
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 4
    cfg.global_llm_limit = 2
    rt = cortex_py.Runtime(cfg)

    # 注册 Agent，配额 2 tool / 1 llm
    rt.register_agent("coder", cortex_py.AgentQuota(
        max_concurrent_tools=2,
        max_concurrent_llm=1,
        priority=0,
    ))

    # 获取 slot
    ok1 = rt.acquire_slot("coder", cortex_py.ResourceType.Tool)
    ok2 = rt.acquire_slot("coder", cortex_py.ResourceType.Tool)
    print(f"Slot 1: {ok1}, Slot 2: {ok2}")  # True, True

    # 第 3 个超出配额（50ms 超时）
    from datetime import timedelta
    ok3 = rt.acquire_slot("coder", cortex_py.ResourceType.Tool,
                          timedelta(milliseconds=50))
    print(f"Slot 3 (over quota): {ok3}")  # False

    # 释放后可再次获取
    rt.release_slot("coder", cortex_py.ResourceType.Tool)
    ok4 = rt.acquire_slot("coder", cortex_py.ResourceType.Tool)
    print(f"Slot 4 (after release): {ok4}")  # True

    # 清理
    rt.release_slot("coder", cortex_py.ResourceType.Tool)
    rt.release_slot("coder", cortex_py.ResourceType.Tool)
    rt.unregister_agent("coder")
    print("Done!")

if __name__ == "__main__":
    main()
