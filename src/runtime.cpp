/// @file runtime.cpp
/// @brief Runtime Facade 实现（Phase 1 骨架）
#include <cortex/runtime.hpp>

namespace cortex {

Runtime::Runtime(RuntimeConfig config) : config_(config) {}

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

}  // namespace cortex
