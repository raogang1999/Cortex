# Changelog

All notable changes to this project will be documented in this file.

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
