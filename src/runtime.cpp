/// @file runtime.cpp
/// @brief Runtime Facade 实现 — ACL + Admission + ToolExecutor 统一入口
#include <cortex/runtime.hpp>
#include <cortex/errors.hpp>

namespace cortex {

Runtime::Runtime(RuntimeConfig config)
    : config_(std::move(config)),
      admission_(config_.global_tool_limit, config_.global_llm_limit),
      cell_mgr_(std::make_unique<cell::CellManager>(config_.cell_options)),
      pool_(std::make_unique<nexus::async::ThreadPool>(config_.thread_pool_size)),
      executor_(std::make_unique<ToolExecutor>(*cell_mgr_, *pool_, registry_))
{}

Runtime::~Runtime() = default;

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

// ── Agent 准入管理 ──

void Runtime::register_agent(const std::string& agent_id,
                             AgentQuota quota) {
    admission_.register_agent(agent_id, quota);
}

void Runtime::unregister_agent(const std::string& agent_id) {
    admission_.unregister_agent(agent_id);
}

bool Runtime::acquire_slot(const std::string& agent_id,
                           ResourceType type,
                           std::chrono::milliseconds timeout) {
    return admission_.acquire(agent_id, type, timeout);
}

void Runtime::release_slot(const std::string& agent_id,
                           ResourceType type) {
    admission_.release(agent_id, type);
}

// ── 工具执行：完整管道 ──

ToolResult Runtime::exec_tool(const ToolRequest& req) {
    // 1. ACL 检查
    if (!registry_.check_access(req.agent_id, req.tool_name)) {
        throw AccessDeniedError(req.agent_id, req.tool_name);
    }

    // 2. 冲突检测（Exclusive 工具）
    if (!executor_->try_acquire_tool_lock(req.agent_id, req.tool_name)) {
        auto tool_opt = registry_.get_tool(req.tool_name);
        // 找出当前持有者（best-effort）
        throw ToolConflictError(req.tool_name, "another agent");
    }

    // 3. Admission 配额
    bool admitted = admission_.acquire(req.agent_id, ResourceType::Tool,
                                       req.timeout);
    if (!admitted) {
        executor_->release_tool_lock(req.agent_id, req.tool_name);
        throw QuotaTimeoutError(req.agent_id, ResourceType::Tool);
    }

    // 4. 执行
    ToolResult result;
    try {
        result = executor_->exec_sync(req);
    } catch (...) {
        admission_.release(req.agent_id, ResourceType::Tool);
        executor_->release_tool_lock(req.agent_id, req.tool_name);
        throw;
    }

    // 5. 释放
    admission_.release(req.agent_id, ResourceType::Tool);
    executor_->release_tool_lock(req.agent_id, req.tool_name);

    return result;
}

// ── 冻结/恢复 ──

void Runtime::freeze_agent(const std::string& agent_id) {
    executor_->freeze_agent(agent_id);
}

void Runtime::unfreeze_agent(const std::string& agent_id) {
    executor_->unfreeze_agent(agent_id);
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
