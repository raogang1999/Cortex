/// @file cortex/agent_state_store.hpp
/// @brief Agent 状态管理 — 状态机 + 工具调用统计 + 持久化
#pragma once

#include <cortex/types.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace cortex {

/// Agent 运行状态
enum class AgentStatus {
    Registered,  // 已注册，未活跃
    Active,      // 正在执行
    Frozen,      // 已冻结（容器暂停）
    Terminated   // 已终止
};

/// Agent 状态快照
struct AgentState {
    std::string agent_id;
    AgentStatus status = AgentStatus::Registered;
    std::vector<std::string> active_cell_ids;
    uint64_t total_tool_calls = 0;
    uint64_t total_tool_time_us = 0;
    std::chrono::steady_clock::time_point registered_at;
    std::chrono::steady_clock::time_point last_active;
};

class ToolExecutor;

class AgentStateStore {
public:
    AgentStateStore() = default;
    ~AgentStateStore() = default;

    AgentStateStore(const AgentStateStore&) = delete;
    AgentStateStore& operator=(const AgentStateStore&) = delete;

    /// 注册 Agent
    void register_agent(const std::string& agent_id);

    /// 获取 Agent 状态
    std::optional<AgentState> get_state(const std::string& agent_id) const;

    /// 获取 Agent 状态（可变引用，内部使用）
    AgentStatus get_status(const std::string& agent_id) const;

    /// 工具执行回调
    void on_tool_start(const std::string& agent_id,
                       const std::string& cell_id);
    void on_tool_complete(const std::string& agent_id,
                          const std::string& cell_id,
                          uint64_t elapsed_us);

    /// 冻结 Agent：标记状态
    void freeze(const std::string& agent_id);

    /// 恢复 Agent：恢复状态
    void unfreeze(const std::string& agent_id);

    /// 终止 Agent：标记终止
    void terminate(const std::string& agent_id);

    /// 列出所有活跃/冻结 Agent
    std::vector<std::string> list_active() const;
    std::vector<std::string> list_all() const;

    /// Agent 数量
    size_t agent_count() const;
    size_t active_count() const;
    size_t frozen_count() const;

    /// 持久化
    void flush_to_disk(const std::filesystem::path& path) const;
    void load_from_disk(const std::filesystem::path& path);

private:
    mutable std::shared_mutex mutex_;
    std::unordered_map<std::string, AgentState> agents_;
};

}  // namespace cortex
