"""conftest.py — 设置 Cortex 测试所需的 Python 路径

确保 cortex_py.so（pybind11 binding）和 cortex 包都可以被 import。
运行方式：
    cd build/linux-gcc-debug
    python3 -m pytest ../../tests_py/
"""

import os
import sys

# 1. binding .so 所在目录（build/linux-gcc-debug/python/）
_test_dir = os.path.dirname(os.path.abspath(__file__))
_project_root = os.path.dirname(_test_dir)

# 尝试从 CWD 查找 binding（从 build dir 运行时）
_cwd_python = os.path.join(os.getcwd(), "python")
if os.path.isdir(_cwd_python):
    sys.path.insert(0, _cwd_python)

# 也尝试常见构建目录
for preset in ("linux-gcc-debug", "linux-gcc-release"):
    _build_python = os.path.join(_project_root, "build", preset, "python")
    if os.path.isdir(_build_python):
        sys.path.insert(0, _build_python)
        break

# 2. cortex Python 包（python/cortex/）
_src_python = os.path.join(_project_root, "python")
if _src_python not in sys.path:
    sys.path.insert(0, _src_python)
