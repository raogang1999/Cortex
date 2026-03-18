/// @file cortex/tool_registry.hpp
/// @brief 工具注册表 + ACL（访问控制列表）
#pragma once

#include <cortex/types.hpp>

#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cortex {

class ToolRegistry {
public:
    /// 注册工具
    void register_tool(ToolDescriptor tool);

    /// 注销工具
    void unregister_tool(const std::string& tool_name);

    /// 授权 Agent 使用工具
    void grant(const std::string& agent_id, const std::string& tool_name);

    /// 撤销 Agent 的工具访问权
    void revoke(const std::string& agent_id, const std::string& tool_name);

    /// 检查 Agent 是否有权使用工具
    bool check_access(const std::string& agent_id,
                      const std::string& tool_name) const;

    /// 获取工具描述
    std::optional<ToolDescriptor> get_tool(const std::string& tool_name) const;

    /// 列出 Agent 可用的工具（已授权 + 工具已注册）
    std::vector<std::string> list_tools(const std::string& agent_id) const;

    /// 已注册工具数量
    size_t tool_count() const;

private:
    mutable std::shared_mutex mutex_;
    std::unordered_map<std::string, ToolDescriptor> tools_;
    // ACL: agent_id → {tool_name, ...}
    std::unordered_map<std::string, std::unordered_set<std::string>> acl_;
};

}  // namespace cortex
