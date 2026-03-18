/// @file cortex/errors.hpp
/// @brief Cortex 错误类型层次
#pragma once

#include <cortex/types.hpp>

#include <stdexcept>
#include <string>

namespace cortex {

/// 基类
class CortexError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Agent 无权使用该工具
class AccessDeniedError : public CortexError {
public:
    AccessDeniedError(const std::string& agent_id, const std::string& tool_name)
        : CortexError("Agent '" + agent_id + "' denied access to tool '"
                       + tool_name + "'") {}
};

/// 工具未注册
class ToolNotFoundError : public CortexError {
public:
    explicit ToolNotFoundError(const std::string& tool_name)
        : CortexError("Tool '" + tool_name + "' not found") {}
};

/// 等待配额超时
class QuotaTimeoutError : public CortexError {
public:
    QuotaTimeoutError(const std::string& agent_id, ResourceType type)
        : CortexError("Agent '" + agent_id + "' quota timeout for "
                       + (type == ResourceType::Tool ? "tool" : "llm")) {}
};

/// Agent 未注册
class AgentNotRegisteredError : public CortexError {
public:
    explicit AgentNotRegisteredError(const std::string& agent_id)
        : CortexError("Agent '" + agent_id + "' not registered") {}
};

/// 互斥工具冲突
class ToolConflictError : public CortexError {
public:
    ToolConflictError(const std::string& tool_name,
                      const std::string& holder_id)
        : CortexError("Tool '" + tool_name
                       + "' exclusively held by agent '" + holder_id + "'") {}
};

}  // namespace cortex
