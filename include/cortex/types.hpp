/// @file cortex/types.hpp
/// @brief Cortex 公共数据结构 — ToolRequest, ToolResult, ResourceType, AgentQuota
#pragma once

#include <cell/config.hpp>
#include <cell/result.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace cortex {

/// 资源类型
enum class ResourceType {
    Tool,  // 工具执行（Cell 容器）
    LLM    // LLM API 调用（Python 侧执行，C++ 只管配额）
};

/// 工具的并发模式
enum class ToolConcurrency {
    Shared,    // 多个 Agent 可同时使用
    Exclusive  // 同时只允许一个 Agent 使用
};

/// 工具描述
struct ToolDescriptor {
    std::string name;
    std::string command_template;  // e.g. "/usr/bin/python3"
    ToolConcurrency concurrency = ToolConcurrency::Shared;
    cell::CellConfig default_cell_config;  // 默认隔离配置
};

/// 每个 Agent 的配额配置
struct AgentQuota {
    uint32_t max_concurrent_tools = 4;
    uint32_t max_concurrent_llm = 2;
    uint32_t priority = 0;  // 0 = 普通, 越高越优先
};

/// 工具执行请求
struct ToolRequest {
    std::string agent_id;
    std::string tool_name;
    std::string command;
    std::vector<std::string> args;
    cell::CellConfig cell_config;
    std::chrono::milliseconds timeout{30000};
};

/// 工具执行结果（在 Cell ExecResult 上增加 Agent 语义）
struct ToolResult {
    std::string agent_id;
    std::string tool_name;
    int exit_code = -1;
    cell::ExitReason reason = cell::ExitReason::Normal;
    std::string stdout_data;
    std::string stderr_data;
    cell::ResourceUsage usage;

    bool success() const {
        return exit_code == 0 && reason == cell::ExitReason::Normal;
    }
    bool oom() const { return reason == cell::ExitReason::OOMKilled; }
    bool timeout() const { return reason == cell::ExitReason::TimeoutKilled; }
};

}  // namespace cortex
