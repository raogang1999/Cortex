#!/usr/bin/env python3
"""实验 3.2.2: asyncio + run_in_executor 桥接

目标：将同步 C++ 调用桥接到 asyncio，实现 await 语义

原理：
  - asyncio 事件循环是单线程的
  - C++ 阻塞调用会阻塞事件循环
  - run_in_executor 将阻塞调用扔到线程池，返回 awaitable
  - 结合 GIL 释放，C++ 执行不阻塞 Python 事件循环

运行：
    cd build/linux-gcc-debug/python
    PYTHONPATH=../../../python:. python3 ../../../examples/learning/unit-03/asyncio_bridge.py
"""

import asyncio
import time

import cortex_py

print("=== 实验 3.2.2: asyncio 桥接 ===\n")


async def main():
    from concurrent.futures import ThreadPoolExecutor

    executor = ThreadPoolExecutor(max_workers=4, thread_name_prefix="cortex")
    loop = asyncio.get_running_loop()

    # 1. 基本 run_in_executor 用法
    print("1. run_in_executor 基本用法:")
    reg = cortex_py.ToolRegistry()

    # 异步注册工具
    td = cortex_py.ToolDescriptor("python", "/usr/bin/python3")
    await loop.run_in_executor(executor, reg.register_tool, td)
    await loop.run_in_executor(executor, reg.grant, "coder", "python")

    # 异步查询
    has_access = await loop.run_in_executor(
        executor, reg.check_access, "coder", "python")
    print(f"   coder 有 python 权限: {has_access}")

    tools = await loop.run_in_executor(executor, reg.list_tools, "coder")
    print(f"   coder 可用工具: {tools}")
    print()

    # 2. 并发 async 操作
    print("2. 并发 async 操作:")
    start = time.monotonic()

    # 同时注册 5 个工具
    tasks = []
    for i in range(5):
        td = cortex_py.ToolDescriptor(f"tool_{i}", f"/bin/tool_{i}")
        tasks.append(loop.run_in_executor(executor, reg.register_tool, td))
    await asyncio.gather(*tasks)

    # 同时授权
    tasks = [
        loop.run_in_executor(executor, reg.grant, "agent", f"tool_{i}")
        for i in range(5)
    ]
    await asyncio.gather(*tasks)

    tools = await loop.run_in_executor(executor, reg.list_tools, "agent")
    elapsed = time.monotonic() - start
    print(f"   注册+授权 5 个工具: {elapsed*1000:.1f}ms")
    print(f"   agent 的工具: {sorted(tools)}")
    print()

    # 3. async 异常处理
    print("3. async 异常处理:")
    try:
        await loop.run_in_executor(
            executor, reg.grant, "x", "nonexistent")
    except cortex_py.ToolNotFoundError as e:
        print(f"   异步异常捕获: {type(e).__name__}: {e}")
    print()

    # 4. 事件循环不被阻塞验证
    print("4. 事件循环不阻塞验证:")

    async def event_loop_task():
        """模拟事件循环中的其他 async 任务"""
        await asyncio.sleep(0.01)
        return "event_loop_alive"

    async def cpp_task():
        """C++ 操作在线程池中执行"""
        await loop.run_in_executor(
            executor, cortex_py._test_gil_release, 50)
        return "cpp_done"

    start = time.monotonic()
    results = await asyncio.gather(cpp_task(), event_loop_task())
    wall = time.monotonic() - start
    print(f"   结果: {results}")
    print(f"   总时间: {wall*1000:.1f}ms (< 100ms = 事件循环未阻塞)")

    executor.shutdown(wait=True)


asyncio.run(main())
