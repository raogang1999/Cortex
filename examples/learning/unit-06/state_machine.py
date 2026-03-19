#!/usr/bin/env python3
"""Unit 6 示例 1: Agent 状态机 — Registered → Active → Frozen → Terminated

演示 Agent 在不同生命阶段的状态转换。
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py

def show(rt, agent_id):
    state = rt.get_agent_state(agent_id)
    if state:
        print(f"  {agent_id}: status={state.status}, "
              f"calls={state.total_tool_calls}")
    else:
        print(f"  {agent_id}: not found")

def main():
    rt = cortex_py.Runtime()

    # 1. 注册 → Registered
    rt.register_agent("coder")
    print("After register:")
    show(rt, "coder")

    # 2. 冻结 → Frozen
    rt.freeze_agent("coder")
    print("After freeze:")
    show(rt, "coder")

    # 3. 恢复 → Registered (无活跃 cell)
    rt.unfreeze_agent("coder")
    print("After unfreeze:")
    show(rt, "coder")

    # 4. 注销 → Terminated
    rt.unregister_agent("coder")
    print("After unregister:")
    show(rt, "coder")

    print("\nAgent list:", rt.list_agents())

if __name__ == "__main__":
    main()
