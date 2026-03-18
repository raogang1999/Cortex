#!/usr/bin/env python3
"""实验 3.2.1: GIL 释放验证

目标：证明 pybind11 绑定中使用 py::call_guard<py::gil_scoped_release>
      后，C++ 调用不会阻塞 Python 线程

原理：
  - Python GIL 保证同一时刻只有一个线程执行 Python 字节码
  - pybind11 的 gil_scoped_release 在 C++ 方法执行期间释放 GIL
  - 释放后，其他 Python 线程可以并行执行

运行：
    cd build/linux-gcc-debug/python
    python3 ../../../examples/learning/unit-03/gil_demo.py
"""

import threading
import time

import cortex_py

print("=== 实验 3.2.1: GIL 释放验证 ===\n")


def python_cpu_work():
    """纯 Python CPU 工作（需要 GIL）"""
    return sum(range(5_000_000))


def cpp_sleep_with_gil_release(ms):
    """C++ sleep（释放 GIL）"""
    cortex_py._test_gil_release(ms)


# ── 串行执行 ──
print("1. 串行执行（依次）:")
start = time.monotonic()
cpp_sleep_with_gil_release(100)
t_cpp = time.monotonic() - start

start = time.monotonic()
python_cpu_work()
t_py = time.monotonic() - start

serial_total = t_cpp + t_py
print(f"   C++ sleep: {t_cpp*1000:.1f}ms")
print(f"   Python工作: {t_py*1000:.1f}ms")
print(f"   串行总时间: {serial_total*1000:.1f}ms")
print()

# ── 并行执行 ──
print("2. 并行执行（线程）:")
results = {}


def run_cpp():
    s = time.monotonic()
    cpp_sleep_with_gil_release(100)
    results["cpp"] = time.monotonic() - s


def run_py():
    s = time.monotonic()
    python_cpu_work()
    results["py"] = time.monotonic() - s


start = time.monotonic()
t1 = threading.Thread(target=run_cpp)
t2 = threading.Thread(target=run_py)
t1.start()
t2.start()
t1.join()
t2.join()
parallel_wall = time.monotonic() - start

print(f"   C++ sleep: {results['cpp']*1000:.1f}ms")
print(f"   Python工作: {results['py']*1000:.1f}ms")
print(f"   并行墙钟:   {parallel_wall*1000:.1f}ms")
print()

# ── 分析 ──
overlap = serial_total - parallel_wall
speedup = serial_total / parallel_wall
print("3. 分析:")
print(f"   串行: {serial_total*1000:.1f}ms")
print(f"   并行: {parallel_wall*1000:.1f}ms")
print(f"   加速比: {speedup:.2f}x")
print(f"   重叠执行: {overlap*1000:.1f}ms")
print()
print(f"   结论: GIL {'已释放' if speedup > 1.2 else '未释放'} ✓"
      if speedup > 1.2
      else f"   结论: GIL 未释放 ✗")
print()
print("   原理: cortex_py C++ 方法使用 py::call_guard<py::gil_scoped_release>")
print("         在 C++ 代码执行期间释放 GIL，Python 线程可以并行执行")
