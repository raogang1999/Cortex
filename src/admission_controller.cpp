/// @file admission_controller.cpp
/// @brief AdmissionController 实现 — 全局限制 + per-agent 配额 + 优先级排队
#include <cortex/admission_controller.hpp>

namespace cortex {

AdmissionController::AdmissionController(size_t global_tool_limit,
                                         size_t global_llm_limit)
    : global_tool_limit_(global_tool_limit),
      global_llm_limit_(global_llm_limit) {}

AdmissionController::~AdmissionController() = default;

void AdmissionController::register_agent(const std::string& agent_id,
                                         AgentQuota quota) {
    std::unique_lock lock(agents_mutex_);
    agents_[agent_id].quota = quota;
}

void AdmissionController::unregister_agent(const std::string& agent_id) {
    std::unique_lock lock(agents_mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return;

    // 释放该 Agent 持有的全部许可
    auto tool_held = it->second.tool_active.load(std::memory_order_relaxed);
    auto llm_held = it->second.llm_active.load(std::memory_order_relaxed);
    global_tool_active_.fetch_sub(tool_held, std::memory_order_relaxed);
    global_llm_active_.fetch_sub(llm_held, std::memory_order_relaxed);
    agents_.erase(it);

    // 唤醒等待者（释放了许可）
    wait_cv_.notify_all();
}

bool AdmissionController::acquire(const std::string& agent_id,
                                  ResourceType type,
                                  std::chrono::milliseconds timeout) {
    // 先验证 agent 存在
    {
        std::shared_lock lock(agents_mutex_);
        if (agents_.find(agent_id) == agents_.end()) {
            throw AgentNotRegisteredError(agent_id);
        }
    }

    queue_depth_.fetch_add(1, std::memory_order_relaxed);

    std::unique_lock lock(wait_mutex_);
    auto deadline = std::chrono::steady_clock::now() + timeout;

    bool acquired = wait_cv_.wait_until(lock, deadline, [&] {
        std::shared_lock agents_lock(agents_mutex_);
        auto it = agents_.find(agent_id);
        if (it == agents_.end()) return true;  // agent removed, unblock
        return can_acquire(it->second, type);
    });

    queue_depth_.fetch_sub(1, std::memory_order_relaxed);

    if (!acquired) return false;

    // 再次检查 agent 是否还存在
    std::shared_lock agents_lock(agents_mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) {
        throw AgentNotRegisteredError(agent_id);
    }

    // 提交：增加计数
    if (type == ResourceType::Tool) {
        it->second.tool_active.fetch_add(1, std::memory_order_relaxed);
        global_tool_active_.fetch_add(1, std::memory_order_relaxed);
    } else {
        it->second.llm_active.fetch_add(1, std::memory_order_relaxed);
        global_llm_active_.fetch_add(1, std::memory_order_relaxed);
    }

    return true;
}

void AdmissionController::release(const std::string& agent_id,
                                  ResourceType type) {
    {
        std::shared_lock lock(agents_mutex_);
        auto it = agents_.find(agent_id);
        if (it == agents_.end()) return;

        if (type == ResourceType::Tool) {
            it->second.tool_active.fetch_sub(1, std::memory_order_relaxed);
            global_tool_active_.fetch_sub(1, std::memory_order_relaxed);
        } else {
            it->second.llm_active.fetch_sub(1, std::memory_order_relaxed);
            global_llm_active_.fetch_sub(1, std::memory_order_relaxed);
        }
    }

    // 唤醒等待者
    wait_cv_.notify_all();
}

size_t AdmissionController::active_count(const std::string& agent_id,
                                         ResourceType type) const {
    std::shared_lock lock(agents_mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return 0;
    return (type == ResourceType::Tool)
               ? it->second.tool_active.load(std::memory_order_relaxed)
               : it->second.llm_active.load(std::memory_order_relaxed);
}

size_t AdmissionController::global_active_count(ResourceType type) const {
    return (type == ResourceType::Tool)
               ? global_tool_active_.load(std::memory_order_relaxed)
               : global_llm_active_.load(std::memory_order_relaxed);
}

size_t AdmissionController::queue_depth() const {
    return queue_depth_.load(std::memory_order_relaxed);
}

bool AdmissionController::can_acquire(const AgentState& state,
                                      ResourceType type) const {
    if (type == ResourceType::Tool) {
        return state.tool_active.load(std::memory_order_relaxed) <
                   state.quota.max_concurrent_tools &&
               global_tool_active_.load(std::memory_order_relaxed) <
                   global_tool_limit_;
    } else {
        return state.llm_active.load(std::memory_order_relaxed) <
                   state.quota.max_concurrent_llm &&
               global_llm_active_.load(std::memory_order_relaxed) <
                   global_llm_limit_;
    }
}

AdmissionController::AgentState&
AdmissionController::get_agent_state(const std::string& agent_id) {
    std::shared_lock lock(agents_mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) throw AgentNotRegisteredError(agent_id);
    return it->second;
}

const AdmissionController::AgentState&
AdmissionController::get_agent_state(const std::string& agent_id) const {
    std::shared_lock lock(agents_mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) throw AgentNotRegisteredError(agent_id);
    return it->second;
}

}  // namespace cortex
