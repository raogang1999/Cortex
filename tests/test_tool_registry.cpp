/// @file test_tool_registry.cpp
/// @brief ToolRegistry + ACL + 错误层次 测试
#include <cortex/errors.hpp>
#include <cortex/runtime.hpp>
#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <thread>
#include <vector>

using namespace cortex;

// ── ToolDescriptor 辅助构造 ──

static ToolDescriptor make_tool(const std::string& name,
                                ToolConcurrency mode = ToolConcurrency::Shared) {
    return ToolDescriptor{
        .name = name,
        .command_template = "/usr/bin/" + name,
        .concurrency = mode,
        .default_cell_config = cell::CellConfig()
            .isolation(cell::IsolationLevel::Partial)
            .memory_mb(256)
            .max_pids(64),
    };
}

// ═══════════════════════════════════════════════════
// ToolRegistry 基本操作
// ═══════════════════════════════════════════════════

TEST(ToolRegistry, RegisterAndGetTool) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));

    auto tool = reg.get_tool("python");
    ASSERT_TRUE(tool.has_value());
    EXPECT_EQ(tool->name, "python");
    EXPECT_EQ(tool->command_template, "/usr/bin/python");
    EXPECT_EQ(tool->concurrency, ToolConcurrency::Shared);
}

TEST(ToolRegistry, GetNonexistentToolReturnsNullopt) {
    ToolRegistry reg;
    EXPECT_FALSE(reg.get_tool("nonexistent").has_value());
}

TEST(ToolRegistry, RegisterOverwritesExisting) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));

    auto updated = make_tool("python");
    updated.command_template = "/usr/local/bin/python3";
    reg.register_tool(updated);

    auto tool = reg.get_tool("python");
    ASSERT_TRUE(tool.has_value());
    EXPECT_EQ(tool->command_template, "/usr/local/bin/python3");
}

TEST(ToolRegistry, UnregisterRemovesTool) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    EXPECT_EQ(reg.tool_count(), 1u);

    reg.unregister_tool("python");
    EXPECT_EQ(reg.tool_count(), 0u);
    EXPECT_FALSE(reg.get_tool("python").has_value());
}

TEST(ToolRegistry, ToolCount) {
    ToolRegistry reg;
    EXPECT_EQ(reg.tool_count(), 0u);

    reg.register_tool(make_tool("python"));
    reg.register_tool(make_tool("node"));
    reg.register_tool(make_tool("bash"));
    EXPECT_EQ(reg.tool_count(), 3u);
}

// ═══════════════════════════════════════════════════
// ACL：授权 / 撤销 / 检查
// ═══════════════════════════════════════════════════

TEST(ToolRegistryACL, GrantAndCheckAccess) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));

    // 未授权 → 无权访问
    EXPECT_FALSE(reg.check_access("coder", "python"));

    // 授权后 → 有权访问
    reg.grant("coder", "python");
    EXPECT_TRUE(reg.check_access("coder", "python"));
}

TEST(ToolRegistryACL, GrantNonexistentToolThrows) {
    ToolRegistry reg;
    EXPECT_THROW(reg.grant("coder", "nonexistent"), ToolNotFoundError);
}

TEST(ToolRegistryACL, RevokeRemovesAccess) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.grant("coder", "python");
    EXPECT_TRUE(reg.check_access("coder", "python"));

    reg.revoke("coder", "python");
    EXPECT_FALSE(reg.check_access("coder", "python"));
}

TEST(ToolRegistryACL, RevokeNonexistentAgentNoThrow) {
    ToolRegistry reg;
    // 撤销不存在的 Agent 不应抛异常
    EXPECT_NO_THROW(reg.revoke("ghost", "python"));
}

TEST(ToolRegistryACL, UnregisterToolRevokesAllAgentAccess) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.grant("coder", "python");
    reg.grant("tester", "python");
    EXPECT_TRUE(reg.check_access("coder", "python"));
    EXPECT_TRUE(reg.check_access("tester", "python"));

    // 注销工具后，所有 Agent 失去权限
    reg.unregister_tool("python");
    EXPECT_FALSE(reg.check_access("coder", "python"));
    EXPECT_FALSE(reg.check_access("tester", "python"));
}

TEST(ToolRegistryACL, CheckAccessForUnregisteredToolReturnsFalse) {
    ToolRegistry reg;
    // 工具未注册，即使 ACL 中有记录也应返回 false
    EXPECT_FALSE(reg.check_access("coder", "python"));
}

TEST(ToolRegistryACL, MultipleAgentsMultipleTools) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.register_tool(make_tool("node"));
    reg.register_tool(make_tool("bash"));

    reg.grant("coder", "python");
    reg.grant("coder", "node");
    reg.grant("tester", "python");
    reg.grant("tester", "bash");

    EXPECT_TRUE(reg.check_access("coder", "python"));
    EXPECT_TRUE(reg.check_access("coder", "node"));
    EXPECT_FALSE(reg.check_access("coder", "bash"));

    EXPECT_TRUE(reg.check_access("tester", "python"));
    EXPECT_FALSE(reg.check_access("tester", "node"));
    EXPECT_TRUE(reg.check_access("tester", "bash"));
}

// ═══════════════════════════════════════════════════
// list_tools
// ═══════════════════════════════════════════════════

TEST(ToolRegistryACL, ListToolsReturnsGrantedAndRegistered) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.register_tool(make_tool("node"));
    reg.register_tool(make_tool("bash"));

    reg.grant("coder", "python");
    reg.grant("coder", "node");

    auto tools = reg.list_tools("coder");
    ASSERT_EQ(tools.size(), 2u);
    // list_tools 返回排序后的结果
    EXPECT_EQ(tools[0], "node");
    EXPECT_EQ(tools[1], "python");
}

TEST(ToolRegistryACL, ListToolsExcludesUnregistered) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.grant("coder", "python");

    // 注销工具后，list_tools 不应返回它
    reg.unregister_tool("python");
    auto tools = reg.list_tools("coder");
    EXPECT_TRUE(tools.empty());
}

TEST(ToolRegistryACL, ListToolsForUnknownAgentReturnsEmpty) {
    ToolRegistry reg;
    auto tools = reg.list_tools("unknown");
    EXPECT_TRUE(tools.empty());
}

// ═══════════════════════════════════════════════════
// 错误类型层次
// ═══════════════════════════════════════════════════

TEST(Errors, AccessDeniedErrorMessage) {
    AccessDeniedError e("coder", "bash");
    std::string msg = e.what();
    EXPECT_NE(msg.find("coder"), std::string::npos);
    EXPECT_NE(msg.find("bash"), std::string::npos);
}

TEST(Errors, ToolNotFoundErrorMessage) {
    ToolNotFoundError e("nonexistent");
    std::string msg = e.what();
    EXPECT_NE(msg.find("nonexistent"), std::string::npos);
}

TEST(Errors, QuotaTimeoutErrorMessage) {
    QuotaTimeoutError e("coder", ResourceType::Tool);
    EXPECT_NE(std::string(e.what()).find("tool"), std::string::npos);

    QuotaTimeoutError e2("coder", ResourceType::LLM);
    EXPECT_NE(std::string(e2.what()).find("llm"), std::string::npos);
}

TEST(Errors, AgentNotRegisteredErrorMessage) {
    AgentNotRegisteredError e("ghost");
    EXPECT_NE(std::string(e.what()).find("ghost"), std::string::npos);
}

TEST(Errors, ToolConflictErrorMessage) {
    ToolConflictError e("file_editor", "agent_a");
    std::string msg = e.what();
    EXPECT_NE(msg.find("file_editor"), std::string::npos);
    EXPECT_NE(msg.find("agent_a"), std::string::npos);
}

TEST(Errors, CortexErrorIsCatchableAsStdException) {
    try {
        throw AccessDeniedError("x", "y");
    } catch (const CortexError& e) {
        // CortexError 基类能捕获
        SUCCEED();
        return;
    }
    FAIL() << "Should have been caught as CortexError";
}

// ═══════════════════════════════════════════════════
// Runtime Facade 委托
// ═══════════════════════════════════════════════════

TEST(Runtime, ToolManagementDelegation) {
    Runtime rt;
    rt.register_tool(make_tool("python"));
    rt.grant_tool("coder", "python");

    EXPECT_TRUE(rt.check_tool_access("coder", "python"));
    EXPECT_FALSE(rt.check_tool_access("coder", "bash"));

    auto tools = rt.list_tools("coder");
    ASSERT_EQ(tools.size(), 1u);
    EXPECT_EQ(tools[0], "python");

    rt.revoke_tool("coder", "python");
    EXPECT_FALSE(rt.check_tool_access("coder", "python"));
}

TEST(Runtime, UnregisterToolViaFacade) {
    Runtime rt;
    rt.register_tool(make_tool("python"));
    rt.grant_tool("coder", "python");

    rt.unregister_tool("python");
    EXPECT_FALSE(rt.check_tool_access("coder", "python"));
}

// ═══════════════════════════════════════════════════
// 并发安全 — 多线程读写
// ═══════════════════════════════════════════════════

TEST(ToolRegistryConcurrency, ConcurrentReadWrite) {
    ToolRegistry reg;
    reg.register_tool(make_tool("python"));
    reg.register_tool(make_tool("node"));

    constexpr int N = 100;
    std::vector<std::thread> threads;

    // 写线程：反复 grant/revoke
    threads.emplace_back([&] {
        for (int i = 0; i < N; ++i) {
            auto agent = "agent_" + std::to_string(i);
            reg.grant(agent, "python");
            reg.revoke(agent, "python");
        }
    });

    // 读线程：反复 check_access
    threads.emplace_back([&] {
        for (int i = 0; i < N; ++i) {
            auto agent = "agent_" + std::to_string(i);
            reg.check_access(agent, "python");
            reg.list_tools(agent);
        }
    });

    // 读线程：反复 get_tool
    threads.emplace_back([&] {
        for (int i = 0; i < N; ++i) {
            reg.get_tool("python");
            reg.tool_count();
        }
    });

    for (auto& t : threads) {
        t.join();
    }

    // 不崩溃 = 通过
    SUCCEED();
}
