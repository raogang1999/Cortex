# Cortex

> 面向 LLM Agent 的本地执行环境 OS 层 — v0.3.0

Cortex 在 [Cell](libs/cell)（容器隔离）和 [Nexus](libs/nexus-async)（异步调度）之上构建 Agent 语义，通过 pybind11 暴露给 Python Agent 框架。

**v0.3.0 新增**：完全 Rootless 模式 — 无需 sudo，普通用户即可运行容器隔离的 Agent 工具执行。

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

# Python 测试（110 tests: binding + SDK + cell_config + langchain + multi_agent）
cd build/linux-gcc-debug
python3 -m pytest ../../tests_py/ -v
```

## Benchmark

```bash
# C++ benchmark（支持 rootless 模式）
./build/linux-gcc-debug/benchmarks/bench_cortex

# Python benchmark
cd build/linux-gcc-debug
python3 ../../benchmarks/bench_cortex.py
```

## Python 使用示例

```python
from cortex import CortexClient
import cortex_py

# 初始化 Runtime
client = CortexClient()
client.runtime.register_agent("coder", cortex_py.AgentQuota())
client.register_tool("python", "/usr/bin/python3")
client.grant("coder", "python")

# 异步工具执行（支持 rootless，无需 sudo）
import asyncio
result = asyncio.run(client.send(
    type="tool", agent_id="coder",
    tool_name="python", command="/usr/bin/python3",
    args=["-c", "print(1+1)"],
    cell_config=cortex_py.CellConfig()
        .isolation(cortex_py.IsolationLevel.Partial)
        .rootless(cortex_py.RootlessMode.Auto)
        .memory_mb(64)))
print(result["stdout"])  # "2\n"
```

## LangChain 集成

```python
from cortex import CortexClient
from cortex.integrations.langchain import create_cortex_tools
import cortex_py

client = CortexClient()
client.runtime.register_agent("coder", cortex_py.AgentQuota())

tools = create_cortex_tools(client, "coder", [
    {"name": "python", "command": "/usr/bin/python3",
     "description": "Execute Python code in isolated container"},
])
# tools 可直接传给 LangChain AgentExecutor
```

详见 [Unit 8 教程](doc/tutorials/unit-08-langchain-integration.md) 和 [examples/langchain/](examples/langchain/)。

## 文档

- [设计文档](doc/08-Cortex设计文档.md)
- [v0.2.0 规划](doc/plan/v0.2.0-langchain-integration.md)
- [Benchmark 报告](doc/benchmark-report.md)
- [SOP 工作流](doc/00-SOP-项目实施工作流.md)
- [教程](doc/tutorials/) — Unit 0~8

## 依赖

| 依赖 | 版本 | 用途 |
|------|------|------|
| GCC | 13+ | C++20 编译 |
| CMake | 3.20+ | 构建系统 |
| Cell | v0.5 | 容器隔离（namespace + cgroup + seccomp + rootless） |
| Nexus | v0.1.0 | 异步线程池 |
| GoogleTest | 1.14.0 | C++ 测试（FetchContent） |
| pybind11 | 2.12.0 | Python binding（FetchContent） |
| nlohmann/json | 3.11.3 | 状态持久化（FetchContent） |
| Python | 3.12+ | Python SDK + 测试 |
| langchain-core | >= 0.2 | LangChain 集成（可选） |

## License

Private — 教学项目
