/// @file test_admission.cpp
/// @brief AdmissionController 测试
#include <cortex/admission_controller.hpp>
#include <cortex/errors.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <vector>

using namespace cortex;
using namespace std::chrono_literals;

// ── 基本注册/注销 ──

class AdmissionBasic : public ::testing::Test {
protected:
    AdmissionController ctrl{4, 2};  // 全局：4 tool, 2 llm
};

TEST_F(AdmissionBasic, RegisterAndAcquire) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    EXPECT_EQ(ctrl.active_count("a", ResourceType::Tool), 1);
    EXPECT_EQ(ctrl.global_active_count(ResourceType::Tool), 1);
}

TEST_F(AdmissionBasic, ReleaseDecrementsCount) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    ctrl.acquire("a", ResourceType::Tool, 100ms);
    ctrl.release("a", ResourceType::Tool);
    EXPECT_EQ(ctrl.active_count("a", ResourceType::Tool), 0);
    EXPECT_EQ(ctrl.global_active_count(ResourceType::Tool), 0);
}

TEST_F(AdmissionBasic, LLMSlots) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::LLM, 100ms));
    EXPECT_EQ(ctrl.active_count("a", ResourceType::LLM), 1);
    EXPECT_EQ(ctrl.global_active_count(ResourceType::LLM), 1);
    ctrl.release("a", ResourceType::LLM);
    EXPECT_EQ(ctrl.global_active_count(ResourceType::LLM), 0);
}

TEST_F(AdmissionBasic, UnregisteredAgentThrows) {
    EXPECT_THROW(ctrl.acquire("ghost", ResourceType::Tool, 100ms),
                 AgentNotRegisteredError);
}

TEST_F(AdmissionBasic, UnregisterReleasesSlots) {
    ctrl.register_agent("a", AgentQuota{4, 2, 0});
    ctrl.acquire("a", ResourceType::Tool, 100ms);
    ctrl.acquire("a", ResourceType::Tool, 100ms);
    EXPECT_EQ(ctrl.global_active_count(ResourceType::Tool), 2);

    ctrl.unregister_agent("a");
    EXPECT_EQ(ctrl.global_active_count(ResourceType::Tool), 0);
}

TEST_F(AdmissionBasic, QueueDepthInitiallyZero) {
    EXPECT_EQ(ctrl.queue_depth(), 0);
}

// ── Per-agent 配额限制 ──

class AdmissionQuota : public ::testing::Test {
protected:
    AdmissionController ctrl{16, 8};
};

TEST_F(AdmissionQuota, PerAgentToolLimit) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    // 第 3 个应超时（配额为 2）
    EXPECT_FALSE(ctrl.acquire("a", ResourceType::Tool, 50ms));
}

TEST_F(AdmissionQuota, PerAgentLLMLimit) {
    ctrl.register_agent("a", AgentQuota{4, 1, 0});
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::LLM, 100ms));
    EXPECT_FALSE(ctrl.acquire("a", ResourceType::LLM, 50ms));
}

TEST_F(AdmissionQuota, MultipleAgentsIndependent) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    ctrl.register_agent("b", AgentQuota{2, 1, 0});

    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    EXPECT_TRUE(ctrl.acquire("b", ResourceType::Tool, 100ms));
    EXPECT_TRUE(ctrl.acquire("b", ResourceType::Tool, 100ms));

    EXPECT_EQ(ctrl.global_active_count(ResourceType::Tool), 4);
}

// ── 全局限制 ──

class AdmissionGlobal : public ::testing::Test {
protected:
    AdmissionController ctrl{2, 1};  // 全局只允许 2 tool, 1 llm
};

TEST_F(AdmissionGlobal, GlobalToolLimit) {
    ctrl.register_agent("a", AgentQuota{4, 2, 0});
    ctrl.register_agent("b", AgentQuota{4, 2, 0});

    EXPECT_TRUE(ctrl.acquire("a", ResourceType::Tool, 100ms));
    EXPECT_TRUE(ctrl.acquire("b", ResourceType::Tool, 100ms));
    // 全局已满，第 3 个应超时
    EXPECT_FALSE(ctrl.acquire("a", ResourceType::Tool, 50ms));
}

TEST_F(AdmissionGlobal, GlobalLLMLimit) {
    ctrl.register_agent("a", AgentQuota{4, 4, 0});
    EXPECT_TRUE(ctrl.acquire("a", ResourceType::LLM, 100ms));
    EXPECT_FALSE(ctrl.acquire("a", ResourceType::LLM, 50ms));
}

// ── 并发：释放后唤醒等待者 ──

class AdmissionConcurrency : public ::testing::Test {
protected:
    AdmissionController ctrl{1, 1};  // 全局只允许 1 tool
};

TEST_F(AdmissionConcurrency, ReleaseUnblocksWaiter) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    ctrl.register_agent("b", AgentQuota{2, 1, 0});

    ctrl.acquire("a", ResourceType::Tool, 100ms);
    // 全局满了

    bool b_acquired = false;
    std::thread waiter([&] {
        b_acquired = ctrl.acquire("b", ResourceType::Tool, 500ms);
    });

    // 等一下让 waiter 进入等待
    std::this_thread::sleep_for(20ms);

    // 释放 a 的 slot
    ctrl.release("a", ResourceType::Tool);

    waiter.join();
    EXPECT_TRUE(b_acquired);
}

TEST_F(AdmissionConcurrency, TimeoutWhenBlocked) {
    ctrl.register_agent("a", AgentQuota{2, 1, 0});
    ctrl.register_agent("b", AgentQuota{2, 1, 0});

    ctrl.acquire("a", ResourceType::Tool, 100ms);

    auto start = std::chrono::steady_clock::now();
    bool result = ctrl.acquire("b", ResourceType::Tool, 50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_GE(elapsed, 45ms);
    EXPECT_LE(elapsed, 200ms);
}

// ── Limits 查询 ──

TEST(AdmissionConfig, GlobalLimits) {
    AdmissionController ctrl(8, 4);
    EXPECT_EQ(ctrl.global_tool_limit(), 8);
    EXPECT_EQ(ctrl.global_llm_limit(), 4);
}
