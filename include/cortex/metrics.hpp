/// @file cortex/metrics.hpp
/// @brief RuntimeMetrics — relaxed atomic 指标收集
#pragma once

#include <atomic>
#include <cstdint>

namespace cortex {

struct RuntimeMetrics {
    // 工具执行指标
    std::atomic<uint64_t> tools_submitted{0};
    std::atomic<uint64_t> tools_completed{0};
    std::atomic<uint64_t> tools_failed{0};
    std::atomic<uint64_t> tools_oom{0};
    std::atomic<uint64_t> tools_timeout{0};
    std::atomic<uint64_t> tools_denied{0};
    std::atomic<uint64_t> tool_exec_time_us{0};

    // 准入控制指标
    std::atomic<uint64_t> admission_acquired{0};
    std::atomic<uint64_t> admission_timeout{0};

    // Agent 指标
    std::atomic<uint64_t> agents_registered{0};
    std::atomic<uint64_t> agents_active{0};
    std::atomic<uint64_t> agents_frozen{0};

    // 不可拷贝（含 atomic），提供快照方法
    RuntimeMetrics() = default;
    RuntimeMetrics(const RuntimeMetrics&) = delete;
    RuntimeMetrics& operator=(const RuntimeMetrics&) = delete;

    /// 返回当前快照（plain 值，可拷贝）
    struct Snapshot {
        uint64_t tools_submitted;
        uint64_t tools_completed;
        uint64_t tools_failed;
        uint64_t tools_oom;
        uint64_t tools_timeout;
        uint64_t tools_denied;
        uint64_t tool_exec_time_us;
        uint64_t admission_acquired;
        uint64_t admission_timeout;
        uint64_t agents_registered;
        uint64_t agents_active;
        uint64_t agents_frozen;
    };

    Snapshot snapshot() const {
        return Snapshot{
            tools_submitted.load(std::memory_order_relaxed),
            tools_completed.load(std::memory_order_relaxed),
            tools_failed.load(std::memory_order_relaxed),
            tools_oom.load(std::memory_order_relaxed),
            tools_timeout.load(std::memory_order_relaxed),
            tools_denied.load(std::memory_order_relaxed),
            tool_exec_time_us.load(std::memory_order_relaxed),
            admission_acquired.load(std::memory_order_relaxed),
            admission_timeout.load(std::memory_order_relaxed),
            agents_registered.load(std::memory_order_relaxed),
            agents_active.load(std::memory_order_relaxed),
            agents_frozen.load(std::memory_order_relaxed),
        };
    }

    void reset() {
        tools_submitted.store(0, std::memory_order_relaxed);
        tools_completed.store(0, std::memory_order_relaxed);
        tools_failed.store(0, std::memory_order_relaxed);
        tools_oom.store(0, std::memory_order_relaxed);
        tools_timeout.store(0, std::memory_order_relaxed);
        tools_denied.store(0, std::memory_order_relaxed);
        tool_exec_time_us.store(0, std::memory_order_relaxed);
        admission_acquired.store(0, std::memory_order_relaxed);
        admission_timeout.store(0, std::memory_order_relaxed);
        agents_registered.store(0, std::memory_order_relaxed);
        agents_active.store(0, std::memory_order_relaxed);
        agents_frozen.store(0, std::memory_order_relaxed);
    }
};

}  // namespace cortex
