#!/usr/bin/env python3
"""实验 2.2.2: 类绑定与方法调用

目标：使用 pybind11 暴露的 ToolDescriptor 和 ToolRegistry

运行：
    cd build/linux-gcc-debug/python
    python3 ../../../examples/learning/unit-02/class_binding.py
"""

import cortex_py

print("=== 实验 2.2.2: 类绑定与方法调用 ===\n")

# 1. 构造 ToolDescriptor（C++ 对象在 Python 中）
td1 = cortex_py.ToolDescriptor("python", "/usr/bin/python3")
td2 = cortex_py.ToolDescriptor(
    "editor", "/usr/bin/vim", cortex_py.ToolConcurrency.Exclusive)

print(f"td1: {td1}")
print(f"  name={td1.name}, cmd={td1.command_template}")
print(f"  concurrency={td1.concurrency}")
print()

print(f"td2: {td2}")
print(f"  concurrency={td2.concurrency} (Exclusive)")
print()

# 2. ToolRegistry — 注册/授权/查询
reg = cortex_py.ToolRegistry()
print(f"空注册表: {reg}")

reg.register_tool(td1)
reg.register_tool(td2)
print(f"注册 2 个工具后: {reg}")

# 3. ACL 操作
reg.grant("alice", "python")
reg.grant("alice", "editor")
reg.grant("bob", "python")

print(f"\nalice 可用工具: {sorted(reg.list_tools('alice'))}")
print(f"bob 可用工具:   {reg.list_tools('bob')}")
print(f"charlie 可用:   {reg.list_tools('charlie')}")

# 4. 属性读写（pybind11 def_readwrite）
td3 = cortex_py.ToolDescriptor()
td3.name = "curl"
td3.command_template = "/usr/bin/curl"
td3.concurrency = cortex_py.ToolConcurrency.Shared
print(f"\n动态构造: {td3}")

# 5. AgentQuota
q = cortex_py.AgentQuota(max_concurrent_tools=8, max_concurrent_llm=4, priority=5)
print(f"配额: {q}")
