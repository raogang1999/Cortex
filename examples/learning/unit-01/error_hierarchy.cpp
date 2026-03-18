/// @file error_hierarchy.cpp
/// @brief Unit 1 实验 1.3 — C++ 异常层次设计
///
/// 演示如何设计一个可扩展的异常继承层次，
/// 让调用者可以按粒度选择捕获范围。
///
/// 编译运行：
///   cmake --build build/linux-gcc-debug --target error_hierarchy
///   ./build/linux-gcc-debug/examples/learning/unit-01/error_hierarchy
///
/// 预期输出：
///   [1] Caught CortexError: Agent 'bot' denied access to tool 'shell'
///   [2] Caught AccessDenied specifically
///   [3] Caught std::exception: Tool 'ghost' not found
///   [4] All error types are CortexError:
///       AccessDeniedError ✓
///       ToolNotFoundError ✓
///       QuotaTimeoutError ✓
///       ToolConflictError ✓

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// ── 异常层次（简化版，与 cortex/errors.hpp 一致） ──

class CortexError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class AccessDeniedError : public CortexError {
public:
    AccessDeniedError(const std::string& agent, const std::string& tool)
        : CortexError("Agent '" + agent + "' denied access to tool '"
                       + tool + "'") {}
};

class ToolNotFoundError : public CortexError {
public:
    explicit ToolNotFoundError(const std::string& tool)
        : CortexError("Tool '" + tool + "' not found") {}
};

class QuotaTimeoutError : public CortexError {
public:
    QuotaTimeoutError(const std::string& agent, const std::string& type)
        : CortexError("Agent '" + agent + "' quota timeout for " + type) {}
};

class ToolConflictError : public CortexError {
public:
    ToolConflictError(const std::string& tool, const std::string& holder)
        : CortexError("Tool '" + tool + "' exclusively held by '"
                       + holder + "'") {}
};

int main() {
    // 1. 用基类 CortexError 捕获所有 Cortex 异常
    try {
        throw AccessDeniedError("bot", "shell");
    } catch (const CortexError& e) {
        std::cout << "[1] Caught CortexError: " << e.what() << "\n";
    }

    // 2. 用具体类型捕获特定异常（更精确的处理）
    try {
        throw AccessDeniedError("bot", "shell");
    } catch (const AccessDeniedError&) {
        std::cout << "[2] Caught AccessDenied specifically\n";
    } catch (const CortexError&) {
        std::cout << "[2] Caught generic CortexError (shouldn't reach here)\n";
    }

    // 3. std::exception 也能捕获（因为 CortexError 继承自 runtime_error）
    try {
        throw ToolNotFoundError("ghost");
    } catch (const std::exception& e) {
        std::cout << "[3] Caught std::exception: " << e.what() << "\n";
    }

    // 4. 验证所有类型都是 CortexError
    std::cout << "[4] All error types are CortexError:\n";

    std::vector<std::pair<std::string, CortexError*>> errors;
    AccessDeniedError e1("a", "b");
    ToolNotFoundError e2("c");
    QuotaTimeoutError e3("d", "tool");
    ToolConflictError e4("e", "f");

    auto test = [](const std::string& name, const CortexError&) {
        std::cout << "    " << name << " ✓\n";
    };

    test("AccessDeniedError", e1);
    test("ToolNotFoundError", e2);
    test("QuotaTimeoutError", e3);
    test("ToolConflictError", e4);

    return 0;
}
