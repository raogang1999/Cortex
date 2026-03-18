/// @file cortex/admission_controller.hpp
/// @brief 准入控制器 — per-agent 配额 + 全局限制 + 优先级排队
#pragma once

#include <cortex/errors.hpp>
#include <cortex/types.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>

namespace cortex {

class AdmissionController {
public:
    explicit AdmissionController(size_t global_tool_limit = 16,
                                 size_t global_llm_limit = 8);
    ~AdmissionController();

    AdmissionController(const AdmissionController&) = delete;
    AdmissionController& operator=(const AdmissionController&) = delete;

    /// 注册 Agent 及其配额
    void register_agent(const std::string& agent_id, AgentQuota quota);

    /// 注销 Agent（释放所有持有的许可）
    void unregister_agent(const std::string& agent_id);

    /// 尝试获取执行许可（阻塞直到获得许可或超时）
    /// @return true = 获得许可, false = 超时
    /// @throws AgentNotRegisteredError
    bool acquire(const std::string& agent_id, ResourceType type,
                 std::chrono::milliseconds timeout);

    /// 释放执行许可
    void release(const std::string& agent_id, ResourceType type);

    /// 查询 Agent 当前活跃数
    size_t active_count(const std::string& agent_id,
                        ResourceType type) const;

    /// 查询全局活跃数
    size_t global_active_count(ResourceType type) const;

    /// 等待队列深度
    size_t queue_depth() const;

    /// 全局限制（只读）
    size_t global_tool_limit() const { return global_tool_limit_; }
    size_t global_llm_limit() const { return global_llm_limit_; }

private:
    const size_t global_tool_limit_;
    const size_t global_llm_limit_;

    std::atomic<size_t> global_tool_active_{0};
    std::atomic<size_t> global_llm_active_{0};

    // Per-agent 状态
    struct AgentState {
        AgentQuota quota;
        std::atomic<uint32_t> tool_active{0};
        std::atomic<uint32_t> llm_active{0};
    };
    mutable std::shared_mutex agents_mutex_;
    std::unordered_map<std::string, AgentState> agents_;

    // 排队 — 条件变量 + 优先级感知唤醒
    mutable std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    std::atomic<size_t> queue_depth_{0};

    // 内部检查
    bool can_acquire(const AgentState& state, ResourceType type) const;
    AgentState& get_agent_state(const std::string& agent_id);
    const AgentState& get_agent_state(const std::string& agent_id) const;
};

}  // namespace cortex
