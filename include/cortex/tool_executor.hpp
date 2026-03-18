/// @file cortex/tool_executor.hpp
/// @brief 工具执行管理器 — Cell 容器执行 + 活跃跟踪 + 冲突检测
#pragma once

#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <cell/cell.hpp>
#include <nexus/async/thread_pool.hpp>

#include <chrono>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace cortex {

class ToolExecutor {
public:
    explicit ToolExecutor(cell::CellManager& cell_mgr,
                          nexus::async::ThreadPool& pool,
                          ToolRegistry& registry);

    /// 同步执行工具调用（在 Cell 容器中）
    /// 调用者负责保证 ACL + Admission 已通过
    ToolResult exec_sync(const ToolRequest& req);

    /// 尝试获取工具的执行锁（Exclusive 模式检查）
    /// @return true = 获得锁, false = 冲突
    bool try_acquire_tool_lock(const std::string& agent_id,
                               const std::string& tool_name);

    /// 释放工具的执行锁
    void release_tool_lock(const std::string& agent_id,
                           const std::string& tool_name);

    /// 冻结某个 Agent 正在运行的容器
    void freeze_agent(const std::string& agent_id);

    /// 恢复某个 Agent 的冻结容器
    void unfreeze_agent(const std::string& agent_id);

    /// 当前全局活跃执行数
    size_t active_count() const;

    /// 按 Agent 查询活跃执行数
    size_t active_count(const std::string& agent_id) const;

    /// 获取 ThreadPool 引用（供 Runtime 构建 Task 用）
    nexus::async::ThreadPool& pool() { return pool_; }

private:
    cell::CellManager& cell_mgr_;
    nexus::async::ThreadPool& pool_;
    ToolRegistry& registry_;

    // 活跃执行跟踪
    mutable std::shared_mutex active_mutex_;
    struct ActiveExec {
        std::string cell_id;
        std::string tool_name;
        std::chrono::steady_clock::time_point start_time;
    };
    std::unordered_multimap<std::string, ActiveExec> active_execs_;

    // 工具冲突锁（Exclusive 模式）
    mutable std::shared_mutex conflict_mutex_;
    // tool_name → 当前持有的 agent_id（仅 Exclusive 工具）
    std::unordered_map<std::string, std::string> exclusive_holders_;

    // 内部辅助
    void track_start(const std::string& agent_id,
                     const std::string& cell_id,
                     const std::string& tool_name);
    void track_end(const std::string& agent_id,
                   const std::string& cell_id);
};

}  // namespace cortex
