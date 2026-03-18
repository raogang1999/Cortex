/// @file tool_executor.cpp
/// @brief ToolExecutor 实现 — Cell 容器执行 + 活跃跟踪 + 冲突检测
#include <cortex/tool_executor.hpp>
#include <cortex/errors.hpp>

namespace cortex {

ToolExecutor::ToolExecutor(cell::CellManager& cell_mgr,
                           nexus::async::ThreadPool& pool,
                           ToolRegistry& registry)
    : cell_mgr_(cell_mgr), pool_(pool), registry_(registry) {}

ToolResult ToolExecutor::exec_sync(const ToolRequest& req) {
    // 查找工具描述以获取默认配置
    auto tool_opt = registry_.get_tool(req.tool_name);
    if (!tool_opt) {
        throw ToolNotFoundError(req.tool_name);
    }

    // 使用请求中的配置或工具默认配置
    const auto& cell_config = req.cell_config;

    // 1. 创建容器
    std::string cell_id = cell_mgr_.create(cell_config);

    // 2. 跟踪活跃执行
    track_start(req.agent_id, cell_id, req.tool_name);

    // 3. 在容器中执行命令
    cell::ExecResult exec_result;
    try {
        exec_result = cell_mgr_.exec(cell_id, req.command, req.args,
                                     req.timeout);
    } catch (...) {
        // 执行失败，清理
        track_end(req.agent_id, cell_id);
        try { cell_mgr_.destroy(cell_id); } catch (...) {}
        throw;
    }

    // 4. 停止跟踪
    track_end(req.agent_id, cell_id);

    // 5. 销毁容器
    try { cell_mgr_.destroy(cell_id); } catch (...) {}

    // 6. 构造结果
    ToolResult result;
    result.agent_id = req.agent_id;
    result.tool_name = req.tool_name;
    result.exit_code = exec_result.exit_code;
    result.reason = exec_result.reason;
    result.stdout_data = std::move(exec_result.stdout_data);
    result.stderr_data = std::move(exec_result.stderr_data);
    result.usage = exec_result.usage;
    return result;
}

bool ToolExecutor::try_acquire_tool_lock(const std::string& agent_id,
                                         const std::string& tool_name) {
    auto tool_opt = registry_.get_tool(tool_name);
    if (!tool_opt) throw ToolNotFoundError(tool_name);

    // Shared 模式不需要锁
    if (tool_opt->concurrency == ToolConcurrency::Shared) return true;

    // Exclusive 模式
    std::unique_lock lock(conflict_mutex_);
    auto it = exclusive_holders_.find(tool_name);
    if (it != exclusive_holders_.end()) {
        if (it->second == agent_id) return true;  // 自己已持有
        return false;  // 被其他 agent 持有
    }
    exclusive_holders_[tool_name] = agent_id;
    return true;
}

void ToolExecutor::release_tool_lock(const std::string& agent_id,
                                     const std::string& tool_name) {
    std::unique_lock lock(conflict_mutex_);
    auto it = exclusive_holders_.find(tool_name);
    if (it != exclusive_holders_.end() && it->second == agent_id) {
        exclusive_holders_.erase(it);
    }
}

void ToolExecutor::freeze_agent(const std::string& agent_id) {
    std::shared_lock lock(active_mutex_);
    auto range = active_execs_.equal_range(agent_id);
    for (auto it = range.first; it != range.second; ++it) {
        try { cell_mgr_.freeze(it->second.cell_id); } catch (...) {}
    }
}

void ToolExecutor::unfreeze_agent(const std::string& agent_id) {
    std::shared_lock lock(active_mutex_);
    auto range = active_execs_.equal_range(agent_id);
    for (auto it = range.first; it != range.second; ++it) {
        try { cell_mgr_.unfreeze(it->second.cell_id); } catch (...) {}
    }
}

size_t ToolExecutor::active_count() const {
    std::shared_lock lock(active_mutex_);
    return active_execs_.size();
}

size_t ToolExecutor::active_count(const std::string& agent_id) const {
    std::shared_lock lock(active_mutex_);
    return active_execs_.count(agent_id);
}

void ToolExecutor::track_start(const std::string& agent_id,
                               const std::string& cell_id,
                               const std::string& tool_name) {
    std::unique_lock lock(active_mutex_);
    active_execs_.emplace(agent_id,
                          ActiveExec{cell_id, tool_name,
                                     std::chrono::steady_clock::now()});
}

void ToolExecutor::track_end(const std::string& agent_id,
                             const std::string& cell_id) {
    std::unique_lock lock(active_mutex_);
    auto range = active_execs_.equal_range(agent_id);
    for (auto it = range.first; it != range.second; ++it) {
        if (it->second.cell_id == cell_id) {
            active_execs_.erase(it);
            return;
        }
    }
}

}  // namespace cortex
