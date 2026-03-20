/// @file cortex/runtime.hpp
/// @brief Runtime Facade — ACL + Admission + ToolExecutor + StateStore + Metrics
#pragma once

#include <cortex/admission_controller.hpp>
#include <cortex/agent_state_store.hpp>
#include <cortex/metrics.hpp>
#include <cortex/storage_proxy.hpp>
#include <cortex/tool_executor.hpp>
#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <cell/cell.hpp>
#include <nexus/async/task.hpp>
#include <nexus/async/thread_pool.hpp>

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace cortex {

struct RuntimeConfig {
    size_t thread_pool_size = 4;
    size_t global_tool_limit = 16;
    size_t global_llm_limit = 8;
    cell::CellManager::Options cell_options;
    std::filesystem::path state_dir = "/tmp/cortex";
    StorageConfig storage_config;     // Engram storage settings
};

class Runtime {
public:
    explicit Runtime(RuntimeConfig config = {});
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // ── 工具管理（Phase 1） ──
    void register_tool(ToolDescriptor tool);
    void unregister_tool(const std::string& tool_name);
    void grant_tool(const std::string& agent_id,
                    const std::string& tool_name);
    void revoke_tool(const std::string& agent_id,
                     const std::string& tool_name);
    bool check_tool_access(const std::string& agent_id,
                           const std::string& tool_name) const;
    std::vector<std::string> list_tools(
        const std::string& agent_id) const;

    // ── Agent 准入管理（Phase 3） ──
    void register_agent(const std::string& agent_id,
                        AgentQuota quota = {});
    void unregister_agent(const std::string& agent_id);
    bool acquire_slot(const std::string& agent_id, ResourceType type,
                      std::chrono::milliseconds timeout
                      = std::chrono::milliseconds{5000});
    void release_slot(const std::string& agent_id, ResourceType type);

    // ── 工具执行（Phase 3） ──
    /// 完整管道：ACL → Admission → Conflict → Cell Exec → Release
    ToolResult exec_tool(const ToolRequest& req);

    // ── 冻结/恢复（Phase 4） ──
    void freeze_agent(const std::string& agent_id);
    void unfreeze_agent(const std::string& agent_id);

    // ── 状态管理（Phase 4） ──
    std::optional<AgentState> get_agent_state(
        const std::string& agent_id) const;
    std::vector<std::string> list_agents() const;

    // ── 生命周期（Phase 4） ──
    bool is_running() const { return running_.load(std::memory_order_relaxed); }
    void shutdown(std::chrono::seconds drain_timeout
                  = std::chrono::seconds{10});

    // ── 可观测性（Phase 4） ──
    RuntimeMetrics::Snapshot get_metrics() const;

    // ── 查询 ──
    size_t active_tool_count() const;
    size_t active_tool_count(const std::string& agent_id) const;
    size_t admission_queue_depth() const;

    // ── 存储操作（Phase 6 — Engram） ──
    /// Ingest file into Engram storage (ACL-checked)
    void storage_ingest(const std::string& agent_id,
                        const std::string& id,
                        const std::string& path,
                        std::span<const std::byte> content,
                        const std::string& file_type = "");

    /// Ingest with pre-computed embedding vector (ACL-checked)
    void storage_ingest(const std::string& agent_id,
                        const std::string& id,
                        const std::string& path,
                        std::span<const std::byte> content,
                        std::span<const float> embedding,
                        const std::string& file_type = "");

    /// Semantic query (ACL-checked)
    auto storage_query(const std::string& agent_id,
                       std::span<const float> query_vec,
                       size_t k = 10) -> std::vector<StorageHit>;

    /// Retrieve file content (ACL-checked)
    auto storage_get(const std::string& agent_id,
                     const std::string& id) -> std::vector<std::byte>;

    /// Retrieve file metadata (ACL-checked)
    auto storage_get_metadata(const std::string& agent_id,
                              const std::string& id) -> engram::Metadata;

    /// Remove file from storage (ACL-checked)
    void storage_remove(const std::string& agent_id,
                        const std::string& id);

    /// Check if file exists
    bool storage_exists(const std::string& id);

    /// Save storage index to disk
    void storage_save();

    /// 获取底层组件引用（供测试用）
    const ToolRegistry& registry() const { return registry_; }
    const AdmissionController& admission() const { return admission_; }
    const AgentStateStore& state_store() const { return state_store_; }
    StorageProxy& storage() { return storage_; }

private:
    RuntimeConfig config_;
    std::atomic<bool> running_{true};
    ToolRegistry registry_;
    AdmissionController admission_;
    AgentStateStore state_store_;
    RuntimeMetrics metrics_;
    StorageProxy storage_;
    std::unique_ptr<cell::CellManager> cell_mgr_;
    std::unique_ptr<nexus::async::ThreadPool> pool_;
    std::unique_ptr<ToolExecutor> executor_;
};

}  // namespace cortex
