#!/usr/bin/env python3
"""Unit 5 示例 1: 完整工具执行管道 — ACL → Admission → Exec

演示 Runtime.exec_tool() 的完整链路。
注意：实际 Cell exec 需要 root + rootfs，这里展示异常路径。
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py

def main():
    rt = cortex_py.Runtime()

    # 注册工具 + Agent
    rt.register_tool(cortex_py.ToolDescriptor("python", "/usr/bin/python3"))
    rt.register_agent("coder", cortex_py.AgentQuota(4, 2, 0))

    # 1. 未授权 → AccessDeniedError
    req = cortex_py.ToolRequest("coder", "python", "/usr/bin/python3")
    try:
        rt.exec_tool(req)
    except cortex_py.AccessDeniedError as e:
        print(f"Step 1 — Access denied (expected): {e}")

    # 2. 授权后 → 进入 Cell 执行（需 root，否则抛异常）
    rt.grant_tool("coder", "python")
    try:
        result = rt.exec_tool(req)
        print(f"Step 2 — exec result: exit_code={result.exit_code}")
    except Exception as e:
        print(f"Step 2 — Cell exec error (need root): {type(e).__name__}: {e}")

    # 3. 未注册的工具 → AccessDeniedError
    bad = cortex_py.ToolRequest("coder", "nonexistent", "/nope")
    try:
        rt.exec_tool(bad)
    except cortex_py.AccessDeniedError as e:
        print(f"Step 3 — Tool not granted (expected): {e}")

    # 查询
    print(f"Active tools: {rt.active_tool_count()}")
    print(f"Queue depth: {rt.admission_queue_depth()}")

    rt.unregister_agent("coder")
    print("Done!")

if __name__ == "__main__":
    main()
