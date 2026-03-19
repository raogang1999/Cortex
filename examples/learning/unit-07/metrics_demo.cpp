/// @file metrics_demo.cpp
/// @brief Unit 7 实验 7.1 — relaxed atomic 指标收集演示
///
/// 演示 RuntimeMetrics 的 snapshot/reset 零开销指标收集。
/// 编译：g++ -std=c++20 -I../../include metrics_demo.cpp -o metrics_demo

#include <cortex/metrics.hpp>

#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

using namespace cortex;
using namespace std::chrono;

int main() {
    printf("=== Unit 7.1: Relaxed Atomic Metrics Demo ===\n\n");

    RuntimeMetrics metrics;

    // 模拟多线程并发更新指标
    constexpr int NUM_THREADS = 4;
    constexpr int OPS_PER_THREAD = 10000;

    auto worker = [&](int id) {
        for (int i = 0; i < OPS_PER_THREAD; ++i) {
            metrics.tools_submitted.fetch_add(1, std::memory_order_relaxed);
            if (i % 10 == 0) {
                metrics.tools_failed.fetch_add(1, std::memory_order_relaxed);
            } else {
                metrics.tools_completed.fetch_add(1, std::memory_order_relaxed);
            }
            metrics.tool_exec_time_us.fetch_add(100, std::memory_order_relaxed);
        }
    };

    auto t0 = steady_clock::now();

    std::vector<std::thread> threads;
    for (int i = 0; i < NUM_THREADS; ++i) {
        threads.emplace_back(worker, i);
    }
    for (auto& t : threads) t.join();

    auto t1 = steady_clock::now();
    auto elapsed = duration_cast<microseconds>(t1 - t0).count();

    // 获取快照
    auto snap = metrics.snapshot();

    printf("Threads:    %d\n", NUM_THREADS);
    printf("Ops/thread: %d\n", OPS_PER_THREAD);
    printf("Total time: %ld us\n\n", elapsed);

    printf("Snapshot:\n");
    printf("  tools_submitted:    %lu\n", snap.tools_submitted);
    printf("  tools_completed:    %lu\n", snap.tools_completed);
    printf("  tools_failed:       %lu\n", snap.tools_failed);
    printf("  tool_exec_time_us:  %lu\n", snap.tool_exec_time_us);

    uint64_t expected_submitted = NUM_THREADS * OPS_PER_THREAD;
    printf("\nExpected submitted:   %lu\n", expected_submitted);
    printf("Actual submitted:     %lu\n", snap.tools_submitted);
    printf("Match: %s\n", snap.tools_submitted == expected_submitted ? "YES" : "NO");

    // 演示 reset
    metrics.reset();
    auto snap2 = metrics.snapshot();
    printf("\nAfter reset:\n");
    printf("  tools_submitted:    %lu (expected 0)\n", snap2.tools_submitted);

    // 测量 snapshot 开销
    constexpr int SNAPSHOT_ITERS = 100000;
    auto t2 = steady_clock::now();
    for (int i = 0; i < SNAPSHOT_ITERS; ++i) {
        auto s = metrics.snapshot();
        (void)s;
    }
    auto t3 = steady_clock::now();
    double ns_per_snapshot = static_cast<double>(
        duration_cast<nanoseconds>(t3 - t2).count()) / SNAPSHOT_ITERS;
    printf("\nSnapshot overhead: %.1f ns/call (%d iterations)\n",
           ns_per_snapshot, SNAPSHOT_ITERS);

    return 0;
}
