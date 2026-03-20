/// @file runtime.cpp
/// @brief Runtime Facade — ACL + Admission + ToolExecutor + StateStore + Metrics
#include <cortex/runtime.hpp>
#include <cortex/errors.hpp>

#include <thread>

namespace cortex {

namespace {
StorageConfig make_storage_config(const RuntimeConfig& cfg) {
    StorageConfig sc = cfg.storage_config;
    if (sc.data_dir.empty()) {
        // Create a unique temp dir per Runtime instance to avoid
        // RocksDB lock conflicts when multiple processes use default config
        auto base = cfg.state_dir / "storage";
        auto unique = base.string() + "_" +
            std::to_string(std::chrono::steady_clock::now()
                               .time_since_epoch().count());
        sc.data_dir = unique;
    }
    return sc;
}
}  // namespace

Runtime::Runtime(RuntimeConfig config)
    : config_(std::move(config)),
      admission_(config_.global_tool_limit, config_.global_llm_limit),
      storage_(make_storage_config(config_)),
      cell_mgr_(std::make_unique<cell::CellManager>(config_.cell_options)),
      pool_(std::make_unique<nexus::async::ThreadPool>(config_.thread_pool_size)),
      executor_(std::make_unique<ToolExecutor>(*cell_mgr_, *pool_, registry_))
{
    // Register "storage" as a built-in tool for ACL management
    ToolDescriptor storage_td;
    storage_td.name = "storage";
    storage_td.command_template = "__builtin__";
    storage_td.concurrency = ToolConcurrency::Shared;
    registry_.register_tool(std::move(storage_td));
}

Runtime::~Runtime() {
    if (running_.load(std::memory_order_relaxed)) {
        try { shutdown(std::chrono::seconds{5}); } catch (...) {}
    }
}

// ── 工具管理：委托给 ToolRegistry ──

void Runtime::register_tool(ToolDescriptor tool) {
    registry_.register_tool(std::move(tool));
}

void Runtime::unregister_tool(const std::string& tool_name) {
    registry_.unregister_tool(tool_name);
}

void Runtime::grant_tool(const std::string& agent_id,
                         const std::string& tool_name) {
    registry_.grant(agent_id, tool_name);
}

void Runtime::revoke_tool(const std::string& agent_id,
                          const std::string& tool_name) {
    registry_.revoke(agent_id, tool_name);
}

bool Runtime::check_tool_access(const std::string& agent_id,
                                const std::string& tool_name) const {
    return registry_.check_access(agent_id, tool_name);
}

std::vector<std::string> Runtime::list_tools(
    const std::string& agent_id) const {
    return registry_.list_tools(agent_id);
}

// ── Agent 管理 ──

void Runtime::register_agent(const std::string& agent_id,
                             AgentQuota quota) {
    admission_.register_agent(agent_id, quota);
    state_store_.register_agent(agent_id);
    metrics_.agents_registered.fetch_add(1, std::memory_order_relaxed);
}

void Runtime::unregister_agent(const std::string& agent_id) {
    state_store_.terminate(agent_id);
    admission_.unregister_agent(agent_id);
}

bool Runtime::acquire_slot(const std::string& agent_id,
                           ResourceType type,
                           std::chrono::milliseconds timeout) {
    if (!running_.load(std::memory_order_relaxed)) {
        throw CortexError("Runtime is shutting down");
    }
    bool ok = admission_.acquire(agent_id, type, timeout);
    if (ok) {
        metrics_.admission_acquired.fetch_add(1, std::memory_order_relaxed);
    } else {
        metrics_.admission_timeout.fetch_add(1, std::memory_order_relaxed);
    }
    return ok;
}

void Runtime::release_slot(const std::string& agent_id,
                           ResourceType type) {
    admission_.release(agent_id, type);
}

// ── 工具执行：完整管道 ──

ToolResult Runtime::exec_tool(const ToolRequest& req) {
    if (!running_.load(std::memory_order_relaxed)) {
        throw CortexError("Runtime is shutting down");
    }

    metrics_.tools_submitted.fetch_add(1, std::memory_order_relaxed);

    // 1. ACL 检查
    if (!registry_.check_access(req.agent_id, req.tool_name)) {
        metrics_.tools_denied.fetch_add(1, std::memory_order_relaxed);
        throw AccessDeniedError(req.agent_id, req.tool_name);
    }

    // 2. 冲突检测（Exclusive 工具）
    if (!executor_->try_acquire_tool_lock(req.agent_id, req.tool_name)) {
        throw ToolConflictError(req.tool_name, "another agent");
    }

    // 3. Admission 配额
    bool admitted = admission_.acquire(req.agent_id, ResourceType::Tool,
                                       req.timeout);
    if (!admitted) {
        executor_->release_tool_lock(req.agent_id, req.tool_name);
        metrics_.admission_timeout.fetch_add(1, std::memory_order_relaxed);
        throw QuotaTimeoutError(req.agent_id, ResourceType::Tool);
    }
    metrics_.admission_acquired.fetch_add(1, std::memory_order_relaxed);

    // 4. 执行
    auto start = std::chrono::steady_clock::now();
    ToolResult result;
    try {
        result = executor_->exec_sync(req);
    } catch (...) {
        admission_.release(req.agent_id, ResourceType::Tool);
        executor_->release_tool_lock(req.agent_id, req.tool_name);
        metrics_.tools_failed.fetch_add(1, std::memory_order_relaxed);
        throw;
    }

    auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();

    // 5. 释放
    admission_.release(req.agent_id, ResourceType::Tool);
    executor_->release_tool_lock(req.agent_id, req.tool_name);

    // 6. 更新指标
    metrics_.tool_exec_time_us.fetch_add(
        static_cast<uint64_t>(elapsed_us), std::memory_order_relaxed);

    if (result.success()) {
        metrics_.tools_completed.fetch_add(1, std::memory_order_relaxed);
    } else {
        metrics_.tools_failed.fetch_add(1, std::memory_order_relaxed);
        if (result.oom()) {
            metrics_.tools_oom.fetch_add(1, std::memory_order_relaxed);
        }
        if (result.timeout()) {
            metrics_.tools_timeout.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // 7. 更新状态
    state_store_.on_tool_complete(req.agent_id, "", static_cast<uint64_t>(elapsed_us));

    return result;
}

// ── 冻结/恢复 ──

void Runtime::freeze_agent(const std::string& agent_id) {
    executor_->freeze_agent(agent_id);
    state_store_.freeze(agent_id);
    metrics_.agents_frozen.fetch_add(1, std::memory_order_relaxed);
}

void Runtime::unfreeze_agent(const std::string& agent_id) {
    executor_->unfreeze_agent(agent_id);
    state_store_.unfreeze(agent_id);
    metrics_.agents_frozen.fetch_sub(1, std::memory_order_relaxed);
}

// ── 状态管理 ──

std::optional<AgentState> Runtime::get_agent_state(
    const std::string& agent_id) const {
    return state_store_.get_state(agent_id);
}

std::vector<std::string> Runtime::list_agents() const {
    return state_store_.list_all();
}

// ── 存储操作（Phase 6 — Engram） ──

static constexpr const char* STORAGE_TOOL_NAME = "storage";

void Runtime::storage_ingest(const std::string& agent_id,
                             const std::string& id,
                             const std::string& path,
                             std::span<const std::byte> content,
                             const std::string& file_type) {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    storage_.ingest(id, path, content, file_type);
}

void Runtime::storage_ingest(const std::string& agent_id,
                             const std::string& id,
                             const std::string& path,
                             std::span<const std::byte> content,
                             std::span<const float> embedding,
                             const std::string& file_type) {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    storage_.ingest(id, path, content, embedding, file_type);
}

auto Runtime::storage_query(const std::string& agent_id,
                            std::span<const float> query_vec,
                            size_t k) -> std::vector<StorageHit> {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    return storage_.query(query_vec, k);
}

auto Runtime::storage_get(const std::string& agent_id,
                          const std::string& id) -> std::vector<std::byte> {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    return storage_.get(id);
}

auto Runtime::storage_get_metadata(const std::string& agent_id,
                                   const std::string& id)
    -> engram::Metadata {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    return storage_.get_metadata(id);
}

void Runtime::storage_remove(const std::string& agent_id,
                             const std::string& id) {
    if (!registry_.check_access(agent_id, STORAGE_TOOL_NAME)) {
        throw AccessDeniedError(agent_id, STORAGE_TOOL_NAME);
    }
    storage_.remove(id);
}

bool Runtime::storage_exists(const std::string& id) {
    return storage_.exists(id);
}

void Runtime::storage_save() {
    storage_.save();
}

// ── 生命周期 ──

void Runtime::shutdown(std::chrono::seconds drain_timeout) {
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false)) {
        return;  // 已经在停机中
    }

    // 1. 等待正在执行的工具完成（带超时）
    auto deadline = std::chrono::steady_clock::now() + drain_timeout;
    while (executor_->active_count() > 0 &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
    }

    // 2. 持久化 Agent 状态 + 存储索引
    try {
        auto state_file = config_.state_dir / "agent_state.json";
        state_store_.flush_to_disk(state_file);
    } catch (...) {
        // best-effort 持久化
    }
    try {
        storage_.save();
    } catch (...) {
        // best-effort
    }

    // 3. 清理：ThreadPool 最后销毁（在析构函数中自动 join）
}

// ── 可观测性 ──

RuntimeMetrics::Snapshot Runtime::get_metrics() const {
    return metrics_.snapshot();
}

// ── 查询 ──

size_t Runtime::active_tool_count() const {
    return executor_->active_count();
}

size_t Runtime::active_tool_count(const std::string& agent_id) const {
    return executor_->active_count(agent_id);
}

size_t Runtime::admission_queue_depth() const {
    return admission_.queue_depth();
}

}  // namespace cortex
