/// @file test_lifecycle.cpp
/// @brief Phase 4 测试 — AgentStateStore + RuntimeMetrics + shutdown
#include <cortex/agent_state_store.hpp>
#include <cortex/errors.hpp>
#include <cortex/metrics.hpp>
#include <cortex/runtime.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace cortex;
using namespace std::chrono_literals;

// ── AgentStateStore 基本操作 ──

class StateStoreBasic : public ::testing::Test {
protected:
    AgentStateStore store;
};

TEST_F(StateStoreBasic, RegisterAndGetState) {
    store.register_agent("a");
    auto state = store.get_state("a");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->agent_id, "a");
    EXPECT_EQ(state->status, AgentStatus::Registered);
    EXPECT_EQ(state->total_tool_calls, 0);
}

TEST_F(StateStoreBasic, GetStateNonexistent) {
    auto state = store.get_state("ghost");
    EXPECT_FALSE(state.has_value());
}

TEST_F(StateStoreBasic, GetStatusThrowsForUnknown) {
    EXPECT_THROW(store.get_status("ghost"), AgentNotRegisteredError);
}

TEST_F(StateStoreBasic, AgentCount) {
    EXPECT_EQ(store.agent_count(), 0);
    store.register_agent("a");
    store.register_agent("b");
    EXPECT_EQ(store.agent_count(), 2);
}

TEST_F(StateStoreBasic, DuplicateRegisterIsIdempotent) {
    store.register_agent("a");
    store.register_agent("a");
    EXPECT_EQ(store.agent_count(), 1);
}

// ── 状态机转换 ──

class StateTransitions : public ::testing::Test {
protected:
    AgentStateStore store;
    void SetUp() override { store.register_agent("a"); }
};

TEST_F(StateTransitions, ToolStartMakesActive) {
    store.on_tool_start("a", "cell-001");
    EXPECT_EQ(store.get_status("a"), AgentStatus::Active);
    EXPECT_EQ(store.active_count(), 1);
}

TEST_F(StateTransitions, ToolCompleteReturnsToRegistered) {
    store.on_tool_start("a", "cell-001");
    store.on_tool_complete("a", "cell-001", 1000);
    EXPECT_EQ(store.get_status("a"), AgentStatus::Registered);
    auto state = store.get_state("a");
    EXPECT_EQ(state->total_tool_calls, 1);
    EXPECT_EQ(state->total_tool_time_us, 1000);
}

TEST_F(StateTransitions, MultipleCellsStayActive) {
    store.on_tool_start("a", "cell-001");
    store.on_tool_start("a", "cell-002");
    store.on_tool_complete("a", "cell-001", 500);
    // Still has cell-002, should remain Active
    EXPECT_EQ(store.get_status("a"), AgentStatus::Active);
    store.on_tool_complete("a", "cell-002", 500);
    EXPECT_EQ(store.get_status("a"), AgentStatus::Registered);
}

TEST_F(StateTransitions, FreezeAndUnfreeze) {
    store.freeze("a");
    EXPECT_EQ(store.get_status("a"), AgentStatus::Frozen);
    EXPECT_EQ(store.frozen_count(), 1);

    store.unfreeze("a");
    EXPECT_EQ(store.get_status("a"), AgentStatus::Registered);
    EXPECT_EQ(store.frozen_count(), 0);
}

TEST_F(StateTransitions, Terminate) {
    store.on_tool_start("a", "cell-001");
    store.terminate("a");
    EXPECT_EQ(store.get_status("a"), AgentStatus::Terminated);
}

TEST_F(StateTransitions, FreezeUnknownThrows) {
    EXPECT_THROW(store.freeze("ghost"), AgentNotRegisteredError);
}

// ── 列表查询 ──

class StateListQuery : public ::testing::Test {
protected:
    AgentStateStore store;
    void SetUp() override {
        store.register_agent("a");
        store.register_agent("b");
        store.register_agent("c");
    }
};

TEST_F(StateListQuery, ListAll) {
    auto all = store.list_all();
    EXPECT_EQ(all.size(), 3);
}

TEST_F(StateListQuery, ListActive) {
    store.on_tool_start("a", "cell-001");
    auto active = store.list_active();
    // a(Active), b(Registered), c(Registered) — all returned by list_active
    EXPECT_EQ(active.size(), 3);
}

TEST_F(StateListQuery, ListActiveExcludesTerminated) {
    store.terminate("c");
    auto active = store.list_active();
    EXPECT_EQ(active.size(), 2);
}

// ── JSON 持久化 ──

class StatePersistence : public ::testing::Test {
protected:
    AgentStateStore store;
    std::filesystem::path tmp_path;

    void SetUp() override {
        tmp_path = std::filesystem::temp_directory_path() / "cortex_test_state.json";
        store.register_agent("coder");
        store.register_agent("reviewer");
    }

    void TearDown() override {
        std::filesystem::remove(tmp_path);
    }
};

TEST_F(StatePersistence, FlushAndLoad) {
    // 添加一些统计数据
    store.on_tool_start("coder", "cell-1");
    store.on_tool_complete("coder", "cell-1", 5000);
    store.on_tool_start("coder", "cell-2");
    store.on_tool_complete("coder", "cell-2", 3000);

    store.flush_to_disk(tmp_path);

    // 验证文件存在并可读
    EXPECT_TRUE(std::filesystem::exists(tmp_path));

    // 加载到新 store
    AgentStateStore loaded;
    loaded.load_from_disk(tmp_path);

    auto state = loaded.get_state("coder");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->total_tool_calls, 2);
    EXPECT_EQ(state->total_tool_time_us, 8000);

    auto reviewer = loaded.get_state("reviewer");
    ASSERT_TRUE(reviewer.has_value());
    EXPECT_EQ(reviewer->total_tool_calls, 0);
}

TEST_F(StatePersistence, LoadFromNonexistentFileIsNoop) {
    AgentStateStore loaded;
    loaded.load_from_disk("/tmp/cortex_nonexistent_xyz.json");
    EXPECT_EQ(loaded.agent_count(), 0);
}

// ── RuntimeMetrics ──

TEST(MetricsTest, SnapshotReflectsUpdates) {
    RuntimeMetrics metrics;
    metrics.tools_submitted.fetch_add(10, std::memory_order_relaxed);
    metrics.tools_completed.fetch_add(8, std::memory_order_relaxed);
    metrics.tools_failed.fetch_add(2, std::memory_order_relaxed);
    metrics.tools_oom.fetch_add(1, std::memory_order_relaxed);

    auto snap = metrics.snapshot();
    EXPECT_EQ(snap.tools_submitted, 10);
    EXPECT_EQ(snap.tools_completed, 8);
    EXPECT_EQ(snap.tools_failed, 2);
    EXPECT_EQ(snap.tools_oom, 1);
}

TEST(MetricsTest, ResetClearsAll) {
    RuntimeMetrics metrics;
    metrics.tools_submitted.fetch_add(5, std::memory_order_relaxed);
    metrics.reset();

    auto snap = metrics.snapshot();
    EXPECT_EQ(snap.tools_submitted, 0);
}

// ── Runtime 集成：Phase 4 功能 ──

class RuntimeLifecycle : public ::testing::Test {
protected:
    Runtime rt;
};

TEST_F(RuntimeLifecycle, RegisterAgentCreatesState) {
    rt.register_agent("coder");
    auto state = rt.get_agent_state("coder");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->status, AgentStatus::Registered);
}

TEST_F(RuntimeLifecycle, ListAgents) {
    rt.register_agent("a");
    rt.register_agent("b");
    auto agents = rt.list_agents();
    EXPECT_EQ(agents.size(), 2);
}

TEST_F(RuntimeLifecycle, UnregisterTerminates) {
    rt.register_agent("a");
    rt.unregister_agent("a");
    auto state = rt.get_agent_state("a");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->status, AgentStatus::Terminated);
}

TEST_F(RuntimeLifecycle, MetricsTrackRegistration) {
    rt.register_agent("a");
    rt.register_agent("b");
    auto m = rt.get_metrics();
    EXPECT_EQ(m.agents_registered, 2);
}

TEST_F(RuntimeLifecycle, IsRunningInitiallyTrue) {
    EXPECT_TRUE(rt.is_running());
}

TEST_F(RuntimeLifecycle, ShutdownSetsNotRunning) {
    rt.shutdown(1s);
    EXPECT_FALSE(rt.is_running());
}

TEST_F(RuntimeLifecycle, ShutdownIdempotent) {
    rt.shutdown(1s);
    rt.shutdown(1s);  // 不应崩溃
    EXPECT_FALSE(rt.is_running());
}

TEST_F(RuntimeLifecycle, AcquireSlotAfterShutdownThrows) {
    rt.register_agent("a");
    rt.shutdown(1s);
    EXPECT_THROW(rt.acquire_slot("a", ResourceType::Tool),
                 CortexError);
}

TEST_F(RuntimeLifecycle, ExecToolAfterShutdownThrows) {
    rt.register_agent("a");
    rt.register_tool(ToolDescriptor{"t", "/bin/t"});
    rt.grant_tool("a", "t");
    rt.shutdown(1s);
    ToolRequest req;
    req.agent_id = "a";
    req.tool_name = "t";
    EXPECT_THROW(rt.exec_tool(req), CortexError);
}

TEST_F(RuntimeLifecycle, FreezeUnfreezeTracksState) {
    rt.register_agent("a");
    rt.freeze_agent("a");
    auto state = rt.get_agent_state("a");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->status, AgentStatus::Frozen);

    rt.unfreeze_agent("a");
    state = rt.get_agent_state("a");
    EXPECT_EQ(state->status, AgentStatus::Registered);
}

TEST_F(RuntimeLifecycle, MetricsTrackDenied) {
    rt.register_agent("a");
    rt.register_tool(ToolDescriptor{"t", "/bin/t"});
    // 不 grant → AccessDenied
    ToolRequest req;
    req.agent_id = "a";
    req.tool_name = "t";
    try { rt.exec_tool(req); } catch (...) {}
    auto m = rt.get_metrics();
    EXPECT_EQ(m.tools_denied, 1);
    EXPECT_EQ(m.tools_submitted, 1);
}
