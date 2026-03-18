#!/usr/bin/env python3
"""实验 2.2.1: pybind11 模块初体验

目标：第一次导入 cortex_py，查看模块结构

运行：
    cd build/linux-gcc-debug/python
    python3 ../../../examples/learning/unit-02/hello_binding.py
"""

import cortex_py

print("=== 实验 2.2.1: pybind11 模块初体验 ===\n")

# 模块版本
print(f"模块: {cortex_py.__name__}")
print(f"版本: {cortex_py.__version__}")
print(f"文档: {cortex_py.__doc__}")
print()

# 查看模块中所有公开名称
public_names = [n for n in dir(cortex_py) if not n.startswith("_")]
print(f"公开 API ({len(public_names)} 个):")
for name in sorted(public_names):
    obj = getattr(cortex_py, name)
    print(f"  {name:30s} → {type(obj).__name__}")
print()

# 枚举值
print("ResourceType 枚举:")
print(f"  Tool = {cortex_py.ResourceType.Tool}")
print(f"  LLM  = {cortex_py.ResourceType.LLM}")
print()

print("ToolConcurrency 枚举:")
print(f"  Shared    = {cortex_py.ToolConcurrency.Shared}")
print(f"  Exclusive = {cortex_py.ToolConcurrency.Exclusive}")
