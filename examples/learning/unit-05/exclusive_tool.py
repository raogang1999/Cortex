#!/usr/bin/env python3
"""Unit 5 示例 2: Exclusive 工具冲突检测

演示 ToolConcurrency.Exclusive 模式下，
多个 Agent 同时使用同一工具时的互斥行为。
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py

def main():
    rt = cortex_py.Runtime()

    # 注册一个 Exclusive 工具
    td = cortex_py.ToolDescriptor(
        "editor", "/usr/bin/vim", cortex_py.ToolConcurrency.Exclusive)
    rt.register_tool(td)

    # 注册一个 Shared 工具
    rt.register_tool(cortex_py.ToolDescriptor("grep", "/usr/bin/grep"))

    # Agent 信息
    rt.register_agent("alice", cortex_py.AgentQuota(4, 2, 0))
    rt.register_agent("bob", cortex_py.AgentQuota(4, 2, 0))

    # Shared 工具：多个 Agent 可以同时 grant
    rt.grant_tool("alice", "grep")
    rt.grant_tool("bob", "grep")
    print("Both alice and bob can access grep (Shared)")

    # Exclusive 工具：grant 不冲突，但 exec 时互斥
    rt.grant_tool("alice", "editor")
    rt.grant_tool("bob", "editor")
    print("Both granted editor, but exec is Exclusive")
    print(f"Alice has access: {rt.check_tool_access('alice', 'editor')}")
    print(f"Bob has access: {rt.check_tool_access('bob', 'editor')}")

    # 注意：实际的冲突检测发生在 exec_tool() 内部
    # try_acquire_tool_lock 会检查 Exclusive 模式
    # 这里仅演示工具注册和权限管理

    rt.unregister_agent("alice")
    rt.unregister_agent("bob")
    print("Done!")

if __name__ == "__main__":
    main()
