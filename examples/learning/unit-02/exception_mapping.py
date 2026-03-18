#!/usr/bin/env python3
"""实验 2.2.3: C++ 异常 → Python 异常映射

目标：验证 C++ 异常穿越 pybind11 后在 Python 中保持层次结构

运行：
    cd build/linux-gcc-debug/python
    python3 ../../../examples/learning/unit-02/exception_mapping.py
"""

import cortex_py

print("=== 实验 2.2.3: 异常映射 ===\n")

reg = cortex_py.ToolRegistry()

# 1. ToolNotFoundError — 对未注册的工具授权
print("1. ToolNotFoundError:")
try:
    reg.grant("alice", "nonexistent_tool")
except cortex_py.ToolNotFoundError as e:
    print(f"   捕获: {type(e).__name__}")
    print(f"   消息: {e}")
print()

# 2. 异常层次验证
print("2. 异常层次:")
print(f"   ToolNotFoundError → CortexError: "
      f"{issubclass(cortex_py.ToolNotFoundError, cortex_py.CortexError)}")
print(f"   CortexError → RuntimeError: "
      f"{issubclass(cortex_py.CortexError, RuntimeError)}")
print()

# 3. 用基类 CortexError 捕获子类异常
print("3. 基类捕获:")
try:
    reg.grant("x", "missing")
except cortex_py.CortexError as e:
    print(f"   CortexError 捕获到: {type(e).__name__}: {e}")
print()

# 4. 用 RuntimeError 捕获（Python 标准层次）
print("4. RuntimeError 捕获:")
try:
    reg.grant("x", "missing2")
except RuntimeError as e:
    print(f"   RuntimeError 捕获到: {type(e).__name__}: {e}")
print()

# 5. 所有异常类型存在性检查
print("5. 异常类型完整性:")
exception_names = [
    "CortexError", "AccessDeniedError", "ToolNotFoundError",
    "QuotaTimeoutError", "AgentNotRegisteredError", "ToolConflictError"
]
for name in exception_names:
    exists = hasattr(cortex_py, name)
    cls = getattr(cortex_py, name)
    parent = cortex_py.CortexError if name != "CortexError" else RuntimeError
    is_sub = issubclass(cls, parent)
    print(f"   {name:30s} exists={exists}  inherits={is_sub}")
