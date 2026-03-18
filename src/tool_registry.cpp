/// @file tool_registry.cpp
/// @brief ToolRegistry 实现
#include <cortex/tool_registry.hpp>
#include <cortex/errors.hpp>

#include <algorithm>
#include <mutex>

namespace cortex {

void ToolRegistry::register_tool(ToolDescriptor tool) {
    std::unique_lock lock(mutex_);
    auto name = tool.name;
    tools_.insert_or_assign(std::move(name), std::move(tool));
}

void ToolRegistry::unregister_tool(const std::string& tool_name) {
    std::unique_lock lock(mutex_);
    tools_.erase(tool_name);
    // 从所有 ACL 中移除该工具
    for (auto& [agent_id, tool_set] : acl_) {
        tool_set.erase(tool_name);
    }
}

void ToolRegistry::grant(const std::string& agent_id,
                         const std::string& tool_name) {
    std::unique_lock lock(mutex_);
    if (tools_.find(tool_name) == tools_.end()) {
        throw ToolNotFoundError(tool_name);
    }
    acl_[agent_id].insert(tool_name);
}

void ToolRegistry::revoke(const std::string& agent_id,
                          const std::string& tool_name) {
    std::unique_lock lock(mutex_);
    auto it = acl_.find(agent_id);
    if (it != acl_.end()) {
        it->second.erase(tool_name);
    }
}

bool ToolRegistry::check_access(const std::string& agent_id,
                                const std::string& tool_name) const {
    std::shared_lock lock(mutex_);
    // 工具必须注册 + Agent 必须被授权
    if (tools_.find(tool_name) == tools_.end()) {
        return false;
    }
    auto it = acl_.find(agent_id);
    if (it == acl_.end()) {
        return false;
    }
    return it->second.count(tool_name) > 0;
}

std::optional<ToolDescriptor> ToolRegistry::get_tool(
    const std::string& tool_name) const {
    std::shared_lock lock(mutex_);
    auto it = tools_.find(tool_name);
    if (it == tools_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<std::string> ToolRegistry::list_tools(
    const std::string& agent_id) const {
    std::shared_lock lock(mutex_);
    std::vector<std::string> result;
    auto it = acl_.find(agent_id);
    if (it == acl_.end()) {
        return result;
    }
    for (const auto& tool_name : it->second) {
        // 只返回仍然注册的工具
        if (tools_.count(tool_name) > 0) {
            result.push_back(tool_name);
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

size_t ToolRegistry::tool_count() const {
    std::shared_lock lock(mutex_);
    return tools_.size();
}

}  // namespace cortex
