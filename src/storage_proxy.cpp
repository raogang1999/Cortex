/// @file storage_proxy.cpp
/// @brief StorageProxy implementation — delegates to Engram StorageEngine
#include <cortex/storage_proxy.hpp>
#include <cortex/errors.hpp>

#include <engram/error.hpp>

#include <filesystem>

namespace cortex {

struct StorageProxy::Impl {
    StorageConfig config;
    engram::StorageEngine engine;

    explicit Impl(StorageConfig cfg)
        : config(std::move(cfg)),
          engine(engram::StorageEngineConfig{
              .data_dir = config.data_dir,
              .index_config = engram::IndexConfig{
                  .dimension = config.vector_dimension}}) {
        std::filesystem::create_directories(config.data_dir);
    }
};

StorageProxy::StorageProxy(StorageConfig config)
    : impl_(std::make_unique<Impl>(std::move(config))) {}

StorageProxy::~StorageProxy() = default;

void StorageProxy::ingest(const std::string& id,
                          const std::string& path,
                          std::span<const std::byte> content,
                          const std::string& file_type) {
    engram::Metadata meta;
    meta.id = id;
    meta.path = path;
    meta.file_type = file_type;
    meta.size_bytes = static_cast<int64_t>(content.size());

    auto result = impl_->engine.put(meta, content);
    if (!result) {
        throw CortexError("storage ingest failed: " +
                          result.error().message);
    }
}

void StorageProxy::ingest(const std::string& id,
                          const std::string& path,
                          std::span<const std::byte> content,
                          std::span<const float> embedding,
                          const std::string& file_type) {
    ingest(id, path, content, file_type);

    auto result = impl_->engine.put_vector(id, embedding);
    if (!result) {
        throw CortexError("storage ingest vector failed: " +
                          result.error().message);
    }
}

auto StorageProxy::query(std::span<const float> query_vec, size_t k)
    -> std::vector<StorageHit> {
    auto result = impl_->engine.search(query_vec, k);
    if (!result) {
        throw CortexError("storage query failed: " +
                          result.error().message);
    }

    std::vector<StorageHit> hits;
    hits.reserve(result->size());
    for (const auto& hit : *result) {
        StorageHit sh;
        sh.id = hit.id;
        sh.score = hit.score;
        // Populate metadata if available
        auto meta = impl_->engine.get_metadata(hit.id);
        if (meta) {
            sh.path = meta->path;
            sh.summary = meta->summary;
        }
        hits.push_back(std::move(sh));
    }
    return hits;
}

auto StorageProxy::get(const std::string& id) -> std::vector<std::byte> {
    auto result = impl_->engine.get_content(id);
    if (!result) {
        throw CortexError("storage get failed: " +
                          result.error().message);
    }
    return std::move(*result);
}

auto StorageProxy::get_metadata(const std::string& id)
    -> engram::Metadata {
    auto result = impl_->engine.get_metadata(id);
    if (!result) {
        throw CortexError("storage get_metadata failed: " +
                          result.error().message);
    }
    return std::move(*result);
}

void StorageProxy::remove(const std::string& id) {
    auto result = impl_->engine.remove(id);
    if (!result) {
        throw CortexError("storage remove failed: " +
                          result.error().message);
    }
}

bool StorageProxy::exists(const std::string& id) {
    return impl_->engine.exists(id);
}

void StorageProxy::save() {
    auto result = impl_->engine.save();
    if (!result) {
        throw CortexError("storage save failed: " +
                          result.error().message);
    }
}

engram::StorageEngine& StorageProxy::engine() {
    return impl_->engine;
}

}  // namespace cortex
