/// @file agent_state_store.cpp
/// @brief AgentStateStore 实现 — 状态机 + 统计 + JSON 持久化
#include <cortex/agent_state_store.hpp>
#include <cortex/errors.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <mutex>

namespace cortex {

void AgentStateStore::register_agent(const std::string& agent_id) {
    std::unique_lock lock(mutex_);
    auto [it, inserted] = agents_.try_emplace(agent_id);
    if (inserted) {
        it->second.agent_id = agent_id;
        it->second.status = AgentStatus::Registered;
        it->second.registered_at = std::chrono::steady_clock::now();
        it->second.last_active = it->second.registered_at;
    }
}

std::optional<AgentState> AgentStateStore::get_state(
    const std::string& agent_id) const {
    std::shared_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return std::nullopt;
    return it->second;
}

AgentStatus AgentStateStore::get_status(const std::string& agent_id) const {
    std::shared_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) {
        throw AgentNotRegisteredError(agent_id);
    }
    return it->second.status;
}

void AgentStateStore::on_tool_start(const std::string& agent_id,
                                    const std::string& cell_id) {
    std::unique_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return;
    it->second.status = AgentStatus::Active;
    it->second.active_cell_ids.push_back(cell_id);
    it->second.last_active = std::chrono::steady_clock::now();
}

void AgentStateStore::on_tool_complete(const std::string& agent_id,
                                       const std::string& cell_id,
                                       uint64_t elapsed_us) {
    std::unique_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return;

    // 移除 cell_id
    auto& cells = it->second.active_cell_ids;
    cells.erase(std::remove(cells.begin(), cells.end(), cell_id),
                cells.end());

    it->second.total_tool_calls++;
    it->second.total_tool_time_us += elapsed_us;
    it->second.last_active = std::chrono::steady_clock::now();

    // 如果没有活跃 cell 了，回到 Registered
    if (cells.empty() && it->second.status == AgentStatus::Active) {
        it->second.status = AgentStatus::Registered;
    }
}

void AgentStateStore::freeze(const std::string& agent_id) {
    std::unique_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) {
        throw AgentNotRegisteredError(agent_id);
    }
    it->second.status = AgentStatus::Frozen;
}

void AgentStateStore::unfreeze(const std::string& agent_id) {
    std::unique_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) {
        throw AgentNotRegisteredError(agent_id);
    }
    it->second.status = it->second.active_cell_ids.empty()
                            ? AgentStatus::Registered
                            : AgentStatus::Active;
}

void AgentStateStore::terminate(const std::string& agent_id) {
    std::unique_lock lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it == agents_.end()) return;
    it->second.status = AgentStatus::Terminated;
    it->second.active_cell_ids.clear();
}

std::vector<std::string> AgentStateStore::list_active() const {
    std::shared_lock lock(mutex_);
    std::vector<std::string> result;
    for (const auto& [id, state] : agents_) {
        if (state.status == AgentStatus::Active ||
            state.status == AgentStatus::Registered) {
            result.push_back(id);
        }
    }
    return result;
}

std::vector<std::string> AgentStateStore::list_all() const {
    std::shared_lock lock(mutex_);
    std::vector<std::string> result;
    result.reserve(agents_.size());
    for (const auto& [id, _] : agents_) {
        result.push_back(id);
    }
    return result;
}

size_t AgentStateStore::agent_count() const {
    std::shared_lock lock(mutex_);
    return agents_.size();
}

size_t AgentStateStore::active_count() const {
    std::shared_lock lock(mutex_);
    size_t count = 0;
    for (const auto& [_, state] : agents_) {
        if (state.status == AgentStatus::Active) count++;
    }
    return count;
}

size_t AgentStateStore::frozen_count() const {
    std::shared_lock lock(mutex_);
    size_t count = 0;
    for (const auto& [_, state] : agents_) {
        if (state.status == AgentStatus::Frozen) count++;
    }
    return count;
}

// ── JSON 持久化 ──

static std::string status_to_string(AgentStatus s) {
    switch (s) {
        case AgentStatus::Registered: return "registered";
        case AgentStatus::Active:     return "active";
        case AgentStatus::Frozen:     return "frozen";
        case AgentStatus::Terminated: return "terminated";
    }
    return "unknown";
}

static AgentStatus string_to_status(const std::string& s) {
    if (s == "registered") return AgentStatus::Registered;
    if (s == "active")     return AgentStatus::Active;
    if (s == "frozen")     return AgentStatus::Frozen;
    if (s == "terminated") return AgentStatus::Terminated;
    return AgentStatus::Registered;
}

void AgentStateStore::flush_to_disk(const std::filesystem::path& path) const {
    std::shared_lock lock(mutex_);
    nlohmann::json j = nlohmann::json::array();

    for (const auto& [id, state] : agents_) {
        nlohmann::json agent;
        agent["agent_id"] = state.agent_id;
        agent["status"] = status_to_string(state.status);
        agent["total_tool_calls"] = state.total_tool_calls;
        agent["total_tool_time_us"] = state.total_tool_time_us;
        j.push_back(std::move(agent));
    }

    // 确保目录存在
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream ofs(path);
    if (!ofs.is_open()) {
        throw CortexError("Failed to open " + path.string() + " for writing");
    }
    ofs << j.dump(2);
}

void AgentStateStore::load_from_disk(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return;

    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        throw CortexError("Failed to open " + path.string() + " for reading");
    }

    nlohmann::json j;
    ifs >> j;

    std::unique_lock lock(mutex_);
    agents_.clear();

    for (const auto& item : j) {
        AgentState state;
        state.agent_id = item.at("agent_id").get<std::string>();
        state.status = string_to_status(
            item.at("status").get<std::string>());
        state.total_tool_calls = item.value("total_tool_calls", uint64_t{0});
        state.total_tool_time_us = item.value("total_tool_time_us", uint64_t{0});
        state.registered_at = std::chrono::steady_clock::now();
        state.last_active = state.registered_at;
        agents_[state.agent_id] = std::move(state);
    }
}

}  // namespace cortex
