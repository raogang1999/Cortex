/// @file verify_linkage.cpp
/// @brief Unit 0 实验 0.3 — 验证 Cell + Nexus 链接成功
///
/// 编译运行：
///   cmake --preset linux-gcc-debug
///   cmake --build build/linux-gcc-debug --target verify_linkage
///   ./build/linux-gcc-debug/examples/learning/unit-00/verify_linkage
///
/// 预期输出：
///   [Cell]  CellConfig created — isolation=Partial, memory=256MB, pids=64
///   [Nexus] ThreadPool created — 2 threads
///   [Nexus] Task executed on thread pool — result: 42
///   [OK]    Both libraries linked and working!

#include <cell/config.hpp>
#include <nexus/async/thread_pool.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    // ── Cell: 构建一个 CellConfig，验证 Builder 模式可用 ──
    auto config = cell::CellConfig()
        .isolation(cell::IsolationLevel::Partial)
        .memory_mb(256)
        .max_pids(64);

    std::cout << "[Cell]  CellConfig created"
              << " — isolation=Partial, memory=256MB, pids=64\n";

    // ── Nexus: 创建 ThreadPool，提交一个简单任务 ──
    nexus::async::ThreadPool pool(2);
    std::cout << "[Nexus] ThreadPool created — "
              << pool.thread_count() << " threads\n";

    std::atomic<int> result{0};
    pool.schedule([&result] {
        result.store(42);
    });

    // 等任务完成
    while (result.load() == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::cout << "[Nexus] Task executed on thread pool — result: "
              << result.load() << "\n";

    std::cout << "[OK]    Both libraries linked and working!\n";
    return 0;
}
