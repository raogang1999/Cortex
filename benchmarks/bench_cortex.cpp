/// @file bench_cortex.cpp
/// @brief Cortex Runtime 性能基准测试
/// 需要 root 权限运行: sudo ./bench_cortex
///
/// 测试项目：
/// B1. ToolRegistry ACL 查询吞吐量
/// B2. AdmissionController acquire/release 延迟
/// B3. 并发准入调度开销（多线程 acquire/release）
/// B4. RuntimeMetrics snapshot 开销
/// B5. Runtime exec_tool 端到端管道延迟
/// B6. 多 Agent 并发吞吐量（低/中/高并发）
/// B7. freeze/unfreeze 延迟
/// B8. Exclusive 工具冲突开销

#include <cortex/admission_controller.hpp>
#include <cortex/metrics.hpp>
#include <cortex/runtime.hpp>
#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

using namespace cortex;
using namespace std::chrono;
using namespace std::chrono_literals;

// ============================================================
// 辅助工具
// ============================================================

struct BenchResult {
    std::string name;
    std::vector<double> samples_us;
    double min_us = 0, max_us = 0, avg_us = 0, median_us = 0;
    double p95_us = 0, p99_us = 0, stddev_us = 0;

    void compute() {
        if (samples_us.empty()) return;
        std::sort(samples_us.begin(), samples_us.end());
        min_us = samples_us.front();
        max_us = samples_us.back();
        avg_us = std::accumulate(samples_us.begin(), samples_us.end(), 0.0)
                 / static_cast<double>(samples_us.size());
        median_us = samples_us[samples_us.size() / 2];
        p95_us = samples_us[static_cast<size_t>(samples_us.size() * 0.95)];
        p99_us = samples_us[static_cast<size_t>(samples_us.size() * 0.99)];

        double variance = 0;
        for (double s : samples_us)
            variance += (s - avg_us) * (s - avg_us);
        stddev_us = std::sqrt(variance / static_cast<double>(samples_us.size()));
    }

    void print() const {
        printf("  %-42s  N=%-5zu  avg=%8.1f  med=%8.1f  p95=%8.1f  "
               "p99=%8.1f  min=%8.1f  max=%8.1f  (us)\n",
               name.c_str(), samples_us.size(), avg_us, median_us,
               p95_us, p99_us, min_us, max_us);
    }

    std::string markdown_row() const {
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "| %-40s | %5zu | %8.1f | %8.1f | %8.1f | %8.1f | %8.1f | %8.1f |",
                 name.c_str(), samples_us.size(), avg_us, median_us,
                 p95_us, p99_us, min_us, max_us);
        return buf;
    }
};

static double elapsed_us(steady_clock::time_point start,
                         steady_clock::time_point end) {
    return static_cast<double>(
        duration_cast<nanoseconds>(end - start).count()) / 1000.0;
}

// ============================================================
// B1. ToolRegistry ACL 查询吞吐量
// ============================================================

static BenchResult bench_registry_lookup(int iterations) {
    BenchResult result;
    result.name = "B1. registry check_access";

    ToolRegistry reg;
    // 注册 10 个工具，5 个 Agent 各授权 5 个工具
    for (int i = 0; i < 10; ++i) {
        ToolDescriptor td;
        td.name = "tool_" + std::to_string(i);
        td.command_template = "/bin/true";
        reg.register_tool(std::move(td));
    }
    for (int a = 0; a < 5; ++a) {
        std::string aid = "agent_" + std::to_string(a);
        for (int t = 0; t < 5; ++t) {
            reg.grant(aid, "tool_" + std::to_string(t + a));
        }
    }

    for (int i = 0; i < iterations; ++i) {
        std::string aid = "agent_" + std::to_string(i % 5);
        std::string tid = "tool_" + std::to_string(i % 10);
        auto t0 = steady_clock::now();
        volatile bool r = reg.check_access(aid, tid);
        (void)r;
        auto t1 = steady_clock::now();
        result.samples_us.push_back(elapsed_us(t0, t1));
    }
    result.compute();
    return result;
}

// ============================================================
// B2. AdmissionController acquire/release 延迟（无争用）
// ============================================================

static BenchResult bench_admission_no_contention(int iterations) {
    BenchResult result;
    result.name = "B2. admission acquire+release (no contention)";

    AdmissionController ac(16, 8);
    ac.register_agent("bench_agent", AgentQuota{4, 2, 0});

    for (int i = 0; i < iterations; ++i) {
        auto t0 = steady_clock::now();
        ac.acquire("bench_agent", ResourceType::Tool, 1000ms);
        ac.release("bench_agent", ResourceType::Tool);
        auto t1 = steady_clock::now();
        result.samples_us.push_back(elapsed_us(t0, t1));
    }
    result.compute();
    return result;
}

// ============================================================
// B3. 并发准入调度开销
// ============================================================

static BenchResult bench_admission_concurrent(int num_agents, int calls_per_agent) {
    BenchResult result;
    result.name = "B3. admission concurrent " + std::to_string(num_agents) +
                  "ag×" + std::to_string(calls_per_agent);

    AdmissionController ac(64, 32);
    for (int a = 0; a < num_agents; ++a) {
        ac.register_agent("ag_" + std::to_string(a), AgentQuota{8, 4, 0});
    }

    std::mutex samples_mutex;
    std::vector<std::thread> threads;
    threads.reserve(num_agents);

    for (int a = 0; a < num_agents; ++a) {
        threads.emplace_back([&, a]() {
            std::string aid = "ag_" + std::to_string(a);
            std::vector<double> local;
            local.reserve(calls_per_agent);
            for (int i = 0; i < calls_per_agent; ++i) {
                auto t0 = steady_clock::now();
                ac.acquire(aid, ResourceType::Tool, 5000ms);
                ac.release(aid, ResourceType::Tool);
                auto t1 = steady_clock::now();
                local.push_back(elapsed_us(t0, t1));
            }
            std::lock_guard lock(samples_mutex);
            result.samples_us.insert(result.samples_us.end(),
                                     local.begin(), local.end());
        });
    }
    for (auto& t : threads) t.join();
    result.compute();
    return result;
}

// ============================================================
// B4. RuntimeMetrics snapshot 开销
// ============================================================

static BenchResult bench_metrics_snapshot(int iterations) {
    BenchResult result;
    result.name = "B4. metrics snapshot";

    RuntimeMetrics metrics;
    // 预填充一些数据模拟真实场景
    metrics.tools_submitted.store(10000, std::memory_order_relaxed);
    metrics.tools_completed.store(9500, std::memory_order_relaxed);
    metrics.tools_failed.store(500, std::memory_order_relaxed);

    for (int i = 0; i < iterations; ++i) {
        auto t0 = steady_clock::now();
        auto snap = metrics.snapshot();
        (void)snap;
        auto t1 = steady_clock::now();
        result.samples_us.push_back(elapsed_us(t0, t1));
    }
    result.compute();
    return result;
}

// ============================================================
// B5. Runtime exec_tool 端到端管道延迟
// ============================================================

static BenchResult bench_exec_tool_e2e(int iterations) {
    BenchResult result;
    result.name = "B5. exec_tool e2e (/bin/true)";

    RuntimeConfig cfg;
    cfg.thread_pool_size = 4;
    cfg.global_tool_limit = 16;
    cfg.cell_options.cgroup_root = "/sys/fs/cgroup/cell";
    Runtime rt(cfg);

    ToolDescriptor td;
    td.name = "true";
    td.command_template = "/bin/true";
    td.concurrency = ToolConcurrency::Shared;
    rt.register_tool(std::move(td));

    rt.register_agent("bench_agent", AgentQuota{8, 2, 0});
    rt.grant_tool("bench_agent", "true");

    ToolRequest req;
    req.agent_id = "bench_agent";
    req.tool_name = "true";
    req.command = "/bin/true";
    req.cell_config = cell::CellConfig()
                          .isolation(cell::IsolationLevel::Partial)
                          .memory_mb(32)
                          .max_pids(16);
    req.timeout = 10000ms;

    // Warmup
    for (int i = 0; i < 3; ++i) {
        rt.exec_tool(req);
    }

    for (int i = 0; i < iterations; ++i) {
        auto t0 = steady_clock::now();
        auto r = rt.exec_tool(req);
        auto t1 = steady_clock::now();
        if (!r.success()) {
            printf("  [WARN] exec_tool failed: exit=%d reason=%d\n",
                   r.exit_code, static_cast<int>(r.reason));
        }
        result.samples_us.push_back(elapsed_us(t0, t1));
    }
    result.compute();
    return result;
}

// ============================================================
// B6. 多 Agent 并发吞吐量
// ============================================================

struct ThroughputResult {
    std::string name;
    int num_agents;
    int calls_per_agent;
    int total_success;
    int total_fail;
    double total_ms;
    double throughput_per_sec;

    void print() const {
        printf("  %-42s  agents=%-3d  calls=%-5d  ok=%-5d  fail=%-3d  "
               "time=%.0fms  throughput=%.1f exec/sec\n",
               name.c_str(), num_agents, calls_per_agent,
               total_success, total_fail, total_ms, throughput_per_sec);
    }

    std::string markdown_row() const {
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "| %-40s | %3d | %5d | %5d | %3d | %8.0f | %8.1f |",
                 name.c_str(), num_agents, calls_per_agent,
                 total_success, total_fail, total_ms, throughput_per_sec);
        return buf;
    }
};

static ThroughputResult bench_concurrent_throughput(int num_agents,
                                                    int calls_per_agent) {
    ThroughputResult result;
    result.name = "B6. throughput " + std::to_string(num_agents) +
                  "ag×" + std::to_string(calls_per_agent);
    result.num_agents = num_agents;
    result.calls_per_agent = calls_per_agent;

    RuntimeConfig cfg;
    cfg.thread_pool_size = std::min(num_agents * 2, 32);
    cfg.global_tool_limit = num_agents * 4;
    cfg.cell_options.cgroup_root = "/sys/fs/cgroup/cell";
    Runtime rt(cfg);

    ToolDescriptor td;
    td.name = "true";
    td.command_template = "/bin/true";
    td.concurrency = ToolConcurrency::Shared;
    rt.register_tool(std::move(td));

    for (int a = 0; a < num_agents; ++a) {
        std::string aid = "agent_" + std::to_string(a);
        rt.register_agent(aid, AgentQuota{8, 2, 0});
        rt.grant_tool(aid, "true");
    }

    std::atomic<int> success_count{0};
    std::atomic<int> fail_count{0};
    std::vector<std::thread> threads;
    threads.reserve(num_agents);

    auto t_start = steady_clock::now();

    for (int a = 0; a < num_agents; ++a) {
        threads.emplace_back([&, a]() {
            std::string aid = "agent_" + std::to_string(a);
            ToolRequest req;
            req.agent_id = aid;
            req.tool_name = "true";
            req.command = "/bin/true";
            req.cell_config = cell::CellConfig()
                                  .isolation(cell::IsolationLevel::Partial)
                                  .memory_mb(32)
                                  .max_pids(16);
            req.timeout = 30000ms;

            for (int i = 0; i < calls_per_agent; ++i) {
                auto r = rt.exec_tool(req);
                if (r.success())
                    success_count.fetch_add(1, std::memory_order_relaxed);
                else
                    fail_count.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& t : threads) t.join();

    auto t_end = steady_clock::now();
    result.total_success = success_count.load();
    result.total_fail = fail_count.load();
    result.total_ms = elapsed_us(t_start, t_end) / 1000.0;
    result.throughput_per_sec = static_cast<double>(result.total_success + result.total_fail)
                                / (result.total_ms / 1000.0);
    return result;
}

// ============================================================
// B7. freeze/unfreeze 延迟
// ============================================================

static BenchResult bench_freeze_unfreeze(int num_agents, int iterations) {
    BenchResult result;
    result.name = "B7. freeze+unfreeze latency";

    RuntimeConfig cfg;
    cfg.thread_pool_size = 4;
    cfg.global_tool_limit = 32;
    cfg.cell_options.cgroup_root = "/sys/fs/cgroup/cell";
    Runtime rt(cfg);

    for (int a = 0; a < num_agents; ++a) {
        std::string aid = "freeze_agent_" + std::to_string(a);
        rt.register_agent(aid, AgentQuota{4, 2, 0});
    }

    for (int i = 0; i < iterations; ++i) {
        std::string aid = "freeze_agent_" + std::to_string(i % num_agents);
        auto t0 = steady_clock::now();
        rt.freeze_agent(aid);
        rt.unfreeze_agent(aid);
        auto t1 = steady_clock::now();
        result.samples_us.push_back(elapsed_us(t0, t1));
    }
    result.compute();
    return result;
}

// ============================================================
// B8. Exclusive 工具冲突开销
// ============================================================

static BenchResult bench_exclusive_contention(int num_agents, int calls_per_agent) {
    BenchResult result;
    result.name = "B8. exclusive contention " + std::to_string(num_agents) + "ag";

    RuntimeConfig cfg;
    cfg.thread_pool_size = num_agents * 2;
    cfg.global_tool_limit = num_agents * 4;
    cfg.cell_options.cgroup_root = "/sys/fs/cgroup/cell";
    Runtime rt(cfg);

    ToolDescriptor td;
    td.name = "exclusive_tool";
    td.command_template = "/bin/true";
    td.concurrency = ToolConcurrency::Exclusive;
    rt.register_tool(std::move(td));

    for (int a = 0; a < num_agents; ++a) {
        std::string aid = "ex_agent_" + std::to_string(a);
        rt.register_agent(aid, AgentQuota{4, 2, 0});
        rt.grant_tool(aid, "exclusive_tool");
    }

    std::mutex samples_mutex;
    std::vector<std::thread> threads;
    threads.reserve(num_agents);

    for (int a = 0; a < num_agents; ++a) {
        threads.emplace_back([&, a]() {
            std::string aid = "ex_agent_" + std::to_string(a);
            ToolRequest req;
            req.agent_id = aid;
            req.tool_name = "exclusive_tool";
            req.command = "/bin/true";
            req.cell_config = cell::CellConfig()
                                  .isolation(cell::IsolationLevel::Partial)
                                  .memory_mb(32)
                                  .max_pids(16);
            req.timeout = 30000ms;

            std::vector<double> local;
            local.reserve(calls_per_agent);
            for (int i = 0; i < calls_per_agent; ++i) {
                auto t0 = steady_clock::now();
                auto r = rt.exec_tool(req);
                auto t1 = steady_clock::now();
                local.push_back(elapsed_us(t0, t1));
            }
            std::lock_guard lock(samples_mutex);
            result.samples_us.insert(result.samples_us.end(),
                                     local.begin(), local.end());
        });
    }
    for (auto& t : threads) t.join();
    result.compute();
    return result;
}

// ============================================================
// main — 运行所有 Benchmark
// ============================================================

int main() {
    printf("============================================================\n");
    printf("  Cortex Runtime Benchmark Suite\n");
    printf("============================================================\n\n");

    bool is_root = (getuid() == 0);

    std::vector<BenchResult> latency_results;
    std::vector<ThroughputResult> throughput_results;

    // ---- B1: Registry ACL 查询 ----
    printf("[B1] ToolRegistry ACL Lookup\n");
    auto b1 = bench_registry_lookup(10000);
    b1.print();
    latency_results.push_back(b1);
    printf("\n");

    // ---- B2: Admission 无争用 ----
    printf("[B2] Admission acquire/release (no contention)\n");
    auto b2 = bench_admission_no_contention(5000);
    b2.print();
    latency_results.push_back(b2);
    printf("\n");

    // ---- B3: 并发准入 ----
    printf("[B3] Admission Concurrent Scheduling\n");
    auto b3a = bench_admission_concurrent(3, 1000);    // 低并发
    b3a.print();
    latency_results.push_back(b3a);

    auto b3b = bench_admission_concurrent(10, 500);    // 中并发
    b3b.print();
    latency_results.push_back(b3b);

    auto b3c = bench_admission_concurrent(50, 100);    // 高并发
    b3c.print();
    latency_results.push_back(b3c);
    printf("\n");

    // ---- B4: Metrics snapshot ----
    printf("[B4] RuntimeMetrics Snapshot\n");
    auto b4 = bench_metrics_snapshot(10000);
    b4.print();
    latency_results.push_back(b4);
    printf("\n");

    // ---- B5-B8: 需要 root 权限 ----
    if (!is_root) {
        printf("[B5-B8] Skipped — requires root (run with sudo)\n\n");
    } else {
        // ---- B5: exec_tool 端到端 ----
        printf("[B5] exec_tool End-to-End Pipeline\n");
        auto b5 = bench_exec_tool_e2e(50);
        b5.print();
        latency_results.push_back(b5);
        printf("\n");

        // ---- B6: 并发吞吐量 ----
        printf("[B6] Concurrent Throughput\n");
        auto b6a = bench_concurrent_throughput(3, 10);    // 低: 3×10
        b6a.print();
        throughput_results.push_back(b6a);

        auto b6b = bench_concurrent_throughput(10, 10);   // 中: 10×10
        b6b.print();
        throughput_results.push_back(b6b);
        printf("\n");

        // ---- B7: freeze/unfreeze ----
        printf("[B7] Freeze/Unfreeze Latency\n");
        auto b7 = bench_freeze_unfreeze(5, 50);
        b7.print();
        latency_results.push_back(b7);
        printf("\n");

        // ---- B8: Exclusive 竞争 ----
        printf("[B8] Exclusive Tool Contention\n");
        auto b8 = bench_exclusive_contention(3, 10);
        b8.print();
        latency_results.push_back(b8);
        printf("\n");
    }

    // ---- 汇总表 ----
    printf("============================================================\n");
    printf("  Latency Summary (Markdown)\n");
    printf("============================================================\n\n");

    printf("| Benchmark                                  |     N |  avg(us) |  med(us) |  p95(us) |  p99(us) |  min(us) |  max(us) |\n");
    printf("|:-------------------------------------------|------:|---------:|---------:|---------:|---------:|---------:|---------:|\n");
    for (const auto& r : latency_results) {
        printf("%s\n", r.markdown_row().c_str());
    }
    printf("\n");

    if (!throughput_results.empty()) {
        printf("============================================================\n");
        printf("  Throughput Summary (Markdown)\n");
        printf("============================================================\n\n");

        printf("| Benchmark                                  | Agents | Calls |   OK  | Fail | Time(ms) | exec/sec |\n");
        printf("|:-------------------------------------------|-------:|------:|------:|-----:|---------:|---------:|\n");
        for (const auto& r : throughput_results) {
            printf("%s\n", r.markdown_row().c_str());
        }
        printf("\n");
    }

    // ---- Metrics 快照 ----
    printf("============================================================\n");
    printf("  Done.\n");
    printf("============================================================\n");

    return 0;
}
