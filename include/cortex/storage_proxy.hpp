/// @file cortex/storage_proxy.hpp
/// @brief StorageProxy — Cortex → Engram adapter with ACL + quota
#pragma once

#include <engram/storage_engine.hpp>
#include <engram/types.hpp>

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace cortex {

/// Configuration for the StorageProxy / Engram engine.
struct StorageConfig {
    std::filesystem::path data_dir;          // Auto-derived from state_dir if empty
    size_t vector_dimension = 1024;
};

/// Result of a storage query (search hit with optional metadata).
struct StorageHit {
    std::string id;
    float score = 0.0f;
    std::string path;
    std::string summary;
};

/// StorageProxy adapts Engram's StorageEngine for use within Cortex.
///
/// This is a thin C++ adapter that:
///   1. Owns the Engram StorageEngine instance
///   2. Provides named operations (ingest/query/get/remove) matched to
///      the `type="storage"` routing in the Python SDK
///   3. ACL + quota enforcement happens at the Runtime level (not here)
///
/// The proxy itself is intentionally ACL-unaware — access control is
/// applied by Runtime before delegating to StorageProxy methods.
class StorageProxy {
public:
    explicit StorageProxy(StorageConfig config = {});
    ~StorageProxy();

    StorageProxy(const StorageProxy&) = delete;
    StorageProxy& operator=(const StorageProxy&) = delete;

    // ── Ingest: store content + metadata ──
    void ingest(const std::string& id,
                const std::string& path,
                std::span<const std::byte> content,
                const std::string& file_type = "");

    // ── Ingest with pre-computed vector ──
    void ingest(const std::string& id,
                const std::string& path,
                std::span<const std::byte> content,
                std::span<const float> embedding,
                const std::string& file_type = "");

    // ── Query: semantic search ──
    auto query(std::span<const float> query_vec, size_t k = 10)
        -> std::vector<StorageHit>;

    // ── Get: retrieve file content by ID ──
    auto get(const std::string& id) -> std::vector<std::byte>;

    // ── Get metadata by ID ──
    auto get_metadata(const std::string& id) -> engram::Metadata;

    // ── Remove: delete file from all stores ──
    void remove(const std::string& id);

    // ── Exists check ──
    bool exists(const std::string& id);

    // ── Save index to disk ──
    void save();

    // ── Access to underlying engine (for advanced / testing) ──
    engram::StorageEngine& engine();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cortex
