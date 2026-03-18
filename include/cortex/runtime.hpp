/// @file cortex/runtime.hpp
/// @brief Runtime Facade — 骨架（Phase 1 仅暴露 ToolRegistry 能力）
#pragma once

#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <string>
#include <vector>

namespace cortex {

struct RuntimeConfig {
    size_t thread_pool_size = 4;
    size_t global_tool_limit = 16;
    size_t global_llm_limit = 8;
};

class Runtime {
public:
    explicit Runtime(RuntimeConfig config = {});
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // ── 工具管理（Phase 1） ──
    void register_tool(ToolDescriptor tool);
    void unregister_tool(const std::string& tool_name);
    void grant_tool(const std::string& agent_id,
                    const std::string& tool_name);
    void revoke_tool(const std::string& agent_id,
                     const std::string& tool_name);
    bool check_tool_access(const std::string& agent_id,
                           const std::string& tool_name) const;
    std::vector<std::string> list_tools(
        const std::string& agent_id) const;

    /// 获取底层 ToolRegistry 的引用（供测试用）
    const ToolRegistry& registry() const { return registry_; }

private:
    RuntimeConfig config_;
    ToolRegistry registry_;
};

}  // namespace cortex
