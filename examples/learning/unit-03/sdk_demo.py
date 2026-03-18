#!/usr/bin/env python3
"""实验 3.2.3: CortexClient SDK 端到端演示

目标：展示完整的 Python SDK 使用流程

运行：
    cd build/linux-gcc-debug/python
    PYTHONPATH=../../../python:. python3 ../../../examples/learning/unit-03/sdk_demo.py
"""

import asyncio

print("=== 实验 3.2.3: CortexClient SDK 演示 ===\n")


async def main():
    # SDK 导入（从 cortex package）
    from cortex import CortexClient

    client = CortexClient()

    # ── 同步 API ──
    print("1. 同步 API:")
    client.register_tool("python", "/usr/bin/python3")
    client.register_tool("bash", "/bin/bash")
    client.register_tool("curl", "/usr/bin/curl")
    print(f"   注册了 3 个工具")

    client.grant("coder", "python")
    client.grant("coder", "bash")
    client.grant("tester", "python")
    client.grant("tester", "curl")

    print(f"   coder 工具:  {sorted(client.list_tools('coder'))}")
    print(f"   tester 工具: {sorted(client.list_tools('tester'))}")
    print()

    # ── 异步 API ──
    print("2. 异步 API:")
    import cortex_py
    await client.register_tool_async(
        "editor", "/usr/bin/vim", cortex_py.ToolConcurrency.Exclusive)
    await client.grant_async("coder", "editor")

    tools = await client.list_tools_async("coder")
    print(f"   coder 异步查询: {sorted(tools)}")
    print()

    # ── 权限检查 ──
    print("3. 权限检查:")
    checks = [
        ("coder", "python"), ("coder", "curl"),
        ("tester", "bash"), ("tester", "curl"),
    ]
    for agent, tool in checks:
        has = await client.check_access_async(agent, tool)
        mark = "✓" if has else "✗"
        print(f"   {agent:8s} → {tool:8s}: {mark}")
    print()

    # ── 撤销 + 异常 ──
    print("4. 撤销与异常:")
    client.revoke("coder", "bash")
    print(f"   撤销 coder→bash 后: {sorted(client.list_tools('coder'))}")

    try:
        client.grant("x", "nonexistent_tool")
    except Exception as e:
        print(f"   异常: {type(e).__name__}: {e}")
    print()

    # ── send() 路由（预览） ──
    print("5. send() 路由（Phase 3 预览）:")
    for msg_type in ["tool", "llm", "state"]:
        try:
            await client.send(type=msg_type, agent_id="coder")
        except NotImplementedError as e:
            print(f"   send(type={msg_type!r}): {e}")

    try:
        await client.send(type="unknown", agent_id="x")
    except ValueError as e:
        print(f"   send(type='unknown'): {e}")

    client.shutdown()
    print("\n=== 演示完成 ===")


asyncio.run(main())
