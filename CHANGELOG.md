# Changelog

All notable changes to this project will be documented in this file.

## [0.4.0] — 2026-03

### Added — Engram Storage Manager 集成 (Phase 6)
- `StorageProxy` C++ 适配层 — Cortex → Engram 存储桥接，管理 StorageEngine 生命周期
- `StorageConfig` + `StorageHit` 数据类型通过 pybind11 暴露
- Runtime 新增 `storage_ingest` / `storage_query` / `storage_get` / `storage_remove` / `storage_exists` / `storage_save` 方法，内置 ACL 检查
- Python SDK `send(type="storage", action="ingest|query|get|remove")` 四种路由
- `"storage"` 作为内置工具自动注册到 ToolRegistry，通过 `grant`/`revoke` 管理访问权限
- C++ 测试 13 个 + Python 测试 22 个 → 总计 80 C++ + 132 Python = 212 测试
- pybind11 新增 `pybind11/stl/filesystem.h` 支持 `std::filesystem::path` 自动转换

### Build
- Engram 作为 `libs/engram` symlink 子库（与 Cell、Nexus-Async 同级）
- CMake: `add_subdirectory(libs/engram)` + `target_link_libraries(cortex_core PUBLIC engram_engine)`

## [0.3.0] — 2026-03

### Added — CellConfig 完整暴露 + Rootless + Agent File Demo
- pybind11 完整暴露 `CellConfig` Builder API — isolation, memory_mb, cpu, max_pids, mount, working_dir, env, seccomp, enable_network, use_overlay + 对应 getter
- `RootlessMode` 枚举暴露 — `Auto` / `ForceOn` / `ForceOff`，支持 `.rootless()` / `.get_rootless()`
- SDK `send(type="tool")` 支持 `cell_config` 参数透传 — Agent 可自定义容器隔离配置
- CellConfig 测试 19 个 → 总计 67 C++ + 110 Python = 177
- Agent File Demo（`Playground/agent-file-demo/`）— LangChain ReAct Agent + Cortex 隔离执行
  - 5 个工具：list_files, read_file, write_file, append_file, run_command
  - 2 个技能：text_stats（文字统计）、weather（天气查询）
  - 命令审批系统 — 白名单 + 动态批准 + 持久化配置
  - 交互模式 — 多轮对话，保留完整历史
  - **完全 Rootless** — 无需 sudo，普通用户直接运行

### Changed
- Cell 升级到 v0.5 — User Namespace rootless 支持（890 exec/sec）
- Playground `main.py` — Pydantic V2 `ConfigDict` 迁移、LangGraph→LangChain `create_agent` 迁移
- Cell benchmark 适配 rootless 模式 — 自动检测 cgroup，优雅跳过不可用项

### Fixed
- Pydantic V2 弃用警告 — `class Config` → `model_config = ConfigDict(...)`
- LangGraph `create_react_agent` 弃用 → `langchain.agents.create_agent`

## [0.2.0] — 2025-03

### Added — LangChain 集成层
- `CortexClient.send()` 三条路由补全：`type="tool"` → C++ exec_tool, `type="llm"` → 配额管理, `type="state"` → Agent 状态查询
- `cortex.integrations.langchain` 模块 — `CortexTool(BaseTool)` 适配器 + `create_cortex_tools()` 工厂函数
- LangChain 演示：单 Agent（`single_agent.py`）、多 Agent ACL 隔离（`multi_agent.py`）、LLM 配额管理（`llm_quota.py`）
- 新增测试：test_sdk_send.py (9), test_langchain.py (12), test_multi_agent.py (8) → 总计 67 C++ + 91 Python = 158
- Unit 8 教程 — LangChain 集成实战（`doc/tutorials/unit-08-langchain-integration.md`）
- `tests_py/conftest.py` — 统一测试路径管理

### Changed
- `python/cortex/sdk.py` — `send()` 从 `NotImplementedError` 替换为完整路由实现
- 设计文档进度看板 — P2~P4 标记为完成

## [0.1.0] — 2025-01

### Added — Phase 5: Performance & Documentation
- C++ benchmark suite (`benchmarks/bench_cortex.cpp`) — ACL 查询、准入调度、指标快照、端到端管道、并发吞吐量、freeze/unfreeze、Exclusive 冲突
- Python benchmark suite (`benchmarks/bench_cortex.py`) — binding 开销、多线程准入、Cortex vs subprocess 对比
- Benchmark 报告 (`doc/benchmark-report.md`)
- Unit 7 教程 — 性能与可观测性（relaxed atomic 指标、benchmark 设计）
- 完整 README（架构图、构建/测试/benchmark 指南、依赖列表）
- 本 CHANGELOG

### Added — Phase 4: Agent 生命周期 (v0.1.0-rc2)
- `AgentStateStore` — Agent 状态机 (Registered→Active→Frozen→Terminated) + JSON 持久化
- `RuntimeMetrics` — relaxed atomic 零开销指标收集（12 个计数器 + snapshot/reset）
- Runtime 优雅停机 — `shutdown(drain_timeout)` + 析构安全
- Runtime 查询 — `get_agent_state()`, `list_agents()`, `get_metrics()`
- Python binding 扩展 — AgentStatus, AgentState, MetricsSnapshot, shutdown
- 29 C++ 测试 + 13 Python 测试 → 总计 134/134

### Added — Phase 3: 准入控制与执行管道 (v0.1.0-rc1)
- `AdmissionController` — per-agent 配额 + 全局限制 + 优先级排队 + condition_variable 阻塞
- `ToolExecutor` — Exclusive/Shared 冲突检测 + Cell 容器执行 + freeze/unfreeze
- `Runtime` Facade — ACL → Admission → Conflict → Cell Exec → Release 完整管道
- Python binding 扩展 — admission, exec_tool, freeze/unfreeze
- 14 C++ 测试 + 12 Python 测试 → 总计 92/92

### Added — Phase 2: Python binding (v0.1.0-beta)
- pybind11 binding (`cortex_py`) — 所有 C++ 类型 + GIL 释放
- Python SDK (`cortex.sdk`) — asyncio bridge (Agent, ToolRegistry)
- 44 Python 测试（binding + SDK）

### Added — Phase 0-1: 项目骨架与工具注册 (v0.1.0-alpha)
- 项目骨架 — CMake 3.20+, C++20, Cell/Nexus 子库集成
- `ToolRegistry` — 工具注册 + ACL 权限管理（per-agent 白名单, shared_mutex 并发安全）
- 类型系统 — ToolDescriptor, ToolRequest, ToolResult, AgentQuota, ResourceType
- 错误层级 — CortexError → ToolNotFoundError, AgentNotRegisteredError, AccessDeniedError
- 24 C++ 测试
