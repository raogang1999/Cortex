/// @file runtime.cpp
/// @brief Runtime Facade — ACL + Admission + ToolExecutor + StateStore + Metrics
#include <cortex/runtime.hpp>
#include <cortex/errors.hpp>

#include <thread>

namespace cortex {

Runtime::Runtime(RuntimeConfig config)
    : config_(std::move(config)),
      admission_(config_.global_tool_limit, config_.global_llm_limit),
      cell_mgr_(std::make_unique<cell::CellManager>(config_.cell_options)),
      pool_(std::make_unique<nexus::async::ThreadPool>(config_.thread_pool_size)),
      executor_(std::make_unique<ToolExecutor>(*cell_mgr_, *pool_, registry_))
{}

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

    // 2. 持久化 Agent 状态
    try {
        auto state_file = config_.state_dir / "agent_state.json";
        state_store_.flush_to_disk(state_file);
    } catch (...) {
        // best-effort 持久化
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
