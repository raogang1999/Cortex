# Cortex

> 面向 LLM Agent 的本地执行环境 OS 层 — v0.1.0

Cortex 在 [Cell](libs/cell)（容器隔离）和 [Nexus](libs/nexus-async)（异步调度）之上构建 Agent 语义，通过 pybind11 暴露给 Python Agent 框架。

## 架构

```
Python Agent SDK (cortex.sdk)
        │
   pybind11 binding (cortex_py)
        │
┌───────┴───────────────────────────┐
│            Runtime Facade          │
│  ┌──────────┐  ┌────────────────┐ │
│  │ToolRegistry│ │AdmissionController│ │
│  │  (ACL)   │  │ (Quota/Priority)  │ │
│  └──────────┘  └────────────────┘ │
│  ┌──────────┐  ┌────────────────┐ │
│  │ToolExecutor│ │AgentStateStore │ │
│  │(Conflict) │  │(State Machine) │ │
│  └──────────┘  └────────────────┘ │
│  ┌──────────┐  ┌────────────────┐ │
│  │RuntimeMetrics│ │   Shutdown    │ │
│  │(relaxed) │  │  (drain/flush) │ │
│  └──────────┘  └────────────────┘ │
└───────┬───────────────┬───────────┘
        │               │
   Cell (容器)      Nexus (线程池)
```

### 核心组件

| 组件 | 职责 |
|------|------|
| **ToolRegistry** | 工具注册 + ACL 权限管理（per-agent 白名单） |
| **AdmissionController** | per-agent 配额 + 全局限制 + 优先级排队 |
| **ToolExecutor** | Exclusive/Shared 冲突检测 + Cell 容器执行 |
| **AgentStateStore** | Agent 生命周期状态机 (Registered→Active→Frozen→Terminated) |
| **RuntimeMetrics** | relaxed atomic 零开销指标收集 |
| **Runtime** | Facade — ACL → Admission → Conflict → Cell Exec → Release |

## 构建

```bash
# Debug 构建（含测试 + 示例 + Python binding）
cmake --preset linux-gcc-debug
cmake --build build/linux-gcc-debug

# Release 构建
cmake --preset linux-gcc-release
cmake --build build/linux-gcc-release

# 带 benchmark 构建
cmake --preset linux-gcc-debug -DCORTEX_BUILD_BENCHMARKS=ON
cmake --build build/linux-gcc-debug --target bench_cortex
```

## 测试

```bash
# C++ 测试（67 tests: registry + admission + lifecycle）
ctest --test-dir build/linux-gcc-debug -L user-tests

# Python 测试（67 tests: binding + SDK）
cd build/linux-gcc-debug
python3 -m pytest ../../tests_py/ -v
```

## Benchmark

```bash
# C++ benchmark（非 root: B1-B4 管理层; root: B5-B8 含容器执行）
./build/linux-gcc-debug/benchmarks/bench_cortex
sudo ./build/linux-gcc-debug/benchmarks/bench_cortex

# Python benchmark
cd build/linux-gcc-debug
python3 ../../benchmarks/bench_cortex.py
```

## Python 使用示例

```python
from cortex import sdk

async def main():
    agent = sdk.Agent("my-agent")
    agent.register_tool("calculator", "/usr/bin/python3")
    tools = await agent.list_tools()
    print(f"Available tools: {tools}")

import asyncio
asyncio.run(main())
```

## 文档

- [设计文档](doc/08-Cortex设计文档.md)
- [Benchmark 报告](doc/benchmark-report.md)
- [SOP 工作流](doc/00-SOP-项目实施工作流.md)
- [教程](doc/tutorials/) — Unit 0~7

## 依赖

| 依赖 | 版本 | 用途 |
|------|------|------|
| GCC | 13+ | C++20 编译 |
| CMake | 3.20+ | 构建系统 |
| Cell | v0.4 | 容器隔离（namespace + cgroup + seccomp） |
| Nexus | v0.1.0 | 异步线程池 |
| GoogleTest | 1.14.0 | C++ 测试（FetchContent） |
| pybind11 | 2.12.0 | Python binding（FetchContent） |
| nlohmann/json | 3.11.3 | 状态持久化（FetchContent） |
| Python | 3.12+ | Python SDK + 测试 |

## License

Private — 教学项目
