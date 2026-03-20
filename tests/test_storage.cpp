/// @file test_storage.cpp
/// @brief Tests for StorageProxy + Runtime storage integration
#include <gtest/gtest.h>

#include <cortex/errors.hpp>
#include <cortex/runtime.hpp>
#include <cortex/storage_proxy.hpp>

#include <cstddef>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

namespace {

auto make_runtime(const std::filesystem::path& dir) -> cortex::Runtime {
    cortex::RuntimeConfig cfg;
    cfg.state_dir = dir / "state";
    cfg.storage_config.data_dir = dir / "storage";
    cfg.storage_config.vector_dimension = 64;
    return cortex::Runtime(cfg);
}

auto random_vector(size_t dim, uint32_t seed = 42) -> std::vector<float> {
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, 1.0f);
    std::vector<float> vec(dim);
    float norm = 0;
    for (auto& v : vec) {
        v = dist(rng);
        norm += v * v;
    }
    norm = std::sqrt(norm);
    for (auto& v : vec) v /= norm;
    return vec;
}

auto make_content(const std::string& text) -> std::vector<std::byte> {
    std::vector<std::byte> data(text.size());
    std::transform(text.begin(), text.end(), data.begin(),
                   [](char c) { return std::byte(c); });
    return data;
}

class StorageProxyTest : public ::testing::Test {
protected:
    void SetUp() override {
        tmp_dir_ = std::filesystem::temp_directory_path() /
                   ("cortex_storage_test_" +
                    std::to_string(std::chrono::steady_clock::now()
                                       .time_since_epoch().count()));
        std::filesystem::create_directories(tmp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(tmp_dir_);
    }

    std::filesystem::path tmp_dir_;
};

// ── StorageProxy Unit Tests ──

TEST_F(StorageProxyTest, IngestAndGet) {
    cortex::StorageConfig cfg;
    cfg.data_dir = tmp_dir_ / "data";
    cfg.vector_dimension = 64;
    cortex::StorageProxy proxy(cfg);

    auto content = make_content("hello world");
    proxy.ingest("f1", "/test/hello.txt", content, "txt");

    auto retrieved = proxy.get("f1");
    EXPECT_EQ(retrieved.size(), content.size());
    EXPECT_TRUE(proxy.exists("f1"));
}

TEST_F(StorageProxyTest, IngestWithVectorAndQuery) {
    cortex::StorageConfig cfg;
    cfg.data_dir = tmp_dir_ / "data";
    cfg.vector_dimension = 64;
    cortex::StorageProxy proxy(cfg);

    auto content = make_content("test document about C++");
    auto vec = random_vector(64, 1);
    proxy.ingest("doc1", "/docs/cpp.md", content, vec, "markdown");

    auto query = random_vector(64, 1);  // Same vector = perfect match
    auto hits = proxy.query(query, 5);
    ASSERT_EQ(hits.size(), 1);
    EXPECT_EQ(hits[0].id, "doc1");
    EXPECT_GT(hits[0].score, 0.9f);
    EXPECT_EQ(hits[0].path, "/docs/cpp.md");
}

TEST_F(StorageProxyTest, GetMetadata) {
    cortex::StorageConfig cfg;
    cfg.data_dir = tmp_dir_ / "data";
    cfg.vector_dimension = 64;
    cortex::StorageProxy proxy(cfg);

    auto content = make_content("content");
    proxy.ingest("m1", "/path/file.py", content, "python");

    auto meta = proxy.get_metadata("m1");
    EXPECT_EQ(meta.id, "m1");
    EXPECT_EQ(meta.path, "/path/file.py");
    EXPECT_EQ(meta.file_type, "python");
}

TEST_F(StorageProxyTest, Remove) {
    cortex::StorageConfig cfg;
    cfg.data_dir = tmp_dir_ / "data";
    cfg.vector_dimension = 64;
    cortex::StorageProxy proxy(cfg);

    auto content = make_content("to delete");
    proxy.ingest("del1", "/tmp/del.txt", content);
    EXPECT_TRUE(proxy.exists("del1"));

    proxy.remove("del1");
    EXPECT_FALSE(proxy.exists("del1"));
}

TEST_F(StorageProxyTest, SavePersists) {
    cortex::StorageConfig cfg;
    cfg.data_dir = tmp_dir_ / "data";
    cfg.vector_dimension = 64;
    cortex::StorageProxy proxy(cfg);

    auto content = make_content("persistent data");
    auto vec = random_vector(64, 42);
    proxy.ingest("p1", "/persist.txt", content, vec);
    proxy.save();

    // Verify the data dir has expected structure
    EXPECT_TRUE(std::filesystem::exists(cfg.data_dir / "metadata"));
    EXPECT_TRUE(std::filesystem::exists(cfg.data_dir / "blobs"));
}

// ── Runtime Storage Integration Tests ──

class RuntimeStorageTest : public ::testing::Test {
protected:
    void SetUp() override {
        tmp_dir_ = std::filesystem::temp_directory_path() /
                   ("cortex_rt_storage_" +
                    std::to_string(std::chrono::steady_clock::now()
                                       .time_since_epoch().count()));
        std::filesystem::create_directories(tmp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(tmp_dir_);
    }

    std::filesystem::path tmp_dir_;
};

TEST_F(RuntimeStorageTest, ACLBlocksUnauthorized) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("agent-1");
    // Don't grant "storage" access

    auto content = make_content("secret");
    EXPECT_THROW(
        rt.storage_ingest("agent-1", "f1", "/test.txt",
                          std::span<const std::byte>(content)),
        cortex::AccessDeniedError);
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, ACLAllowsAuthorized) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("agent-1");
    rt.grant_tool("agent-1", "storage");

    auto content = make_content("allowed data");
    EXPECT_NO_THROW(
        rt.storage_ingest("agent-1", "f1", "/test.txt",
                          std::span<const std::byte>(content)));
    EXPECT_TRUE(rt.storage_exists("f1"));
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, IngestQueryRoundTrip) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("agent-1");
    rt.grant_tool("agent-1", "storage");

    auto content = make_content("C++ programming guide");
    auto vec = random_vector(64, 10);
    rt.storage_ingest("agent-1", "doc1", "/docs/cpp.md",
                      std::span<const std::byte>(content),
                      std::span<const float>(vec), "markdown");

    auto query = random_vector(64, 10);
    auto hits = rt.storage_query("agent-1",
                                 std::span<const float>(query), 5);
    ASSERT_EQ(hits.size(), 1);
    EXPECT_EQ(hits[0].id, "doc1");
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, GetAndRemove) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("agent-1");
    rt.grant_tool("agent-1", "storage");

    auto content = make_content("hello from storage");
    rt.storage_ingest("agent-1", "f2", "/hello.txt",
                      std::span<const std::byte>(content), "txt");

    auto data = rt.storage_get("agent-1", "f2");
    EXPECT_EQ(data.size(), content.size());

    rt.storage_remove("agent-1", "f2");
    EXPECT_FALSE(rt.storage_exists("f2"));
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, ACLIsolationBetweenAgents) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("alice");
    rt.register_agent("bob");
    rt.grant_tool("alice", "storage");
    // Bob not granted storage access

    auto content = make_content("alice's data");
    rt.storage_ingest("alice", "a1", "/alice.txt",
                      std::span<const std::byte>(content));

    // Bob cannot access storage
    auto query = random_vector(64, 1);
    EXPECT_THROW(
        rt.storage_query("bob", std::span<const float>(query), 5),
        cortex::AccessDeniedError);

    // Alice can query
    EXPECT_NO_THROW(
        rt.storage_query("alice", std::span<const float>(query), 5));
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, RevokeRemovesAccess) {
    auto rt = make_runtime(tmp_dir_);
    rt.register_agent("agent-1");
    rt.grant_tool("agent-1", "storage");

    auto content = make_content("data");
    rt.storage_ingest("agent-1", "f1", "/test.txt",
                      std::span<const std::byte>(content));

    rt.revoke_tool("agent-1", "storage");

    EXPECT_THROW(
        rt.storage_get("agent-1", "f1"),
        cortex::AccessDeniedError);
    rt.shutdown();
}

TEST_F(RuntimeStorageTest, StorageSavedOnShutdown) {
    {
        auto rt = make_runtime(tmp_dir_);
        rt.register_agent("agent-1");
        rt.grant_tool("agent-1", "storage");

        auto content = make_content("persistent");
        auto vec = random_vector(64, 42);
        rt.storage_ingest("agent-1", "p1", "/persist.txt",
                          std::span<const std::byte>(content),
                          std::span<const float>(vec));
        rt.shutdown();  // Should save index
    }
    // Verify storage data persists
    auto storage_dir = tmp_dir_ / "storage";
    EXPECT_TRUE(std::filesystem::exists(storage_dir / "metadata"));
    EXPECT_TRUE(std::filesystem::exists(storage_dir / "blobs"));
}

TEST_F(RuntimeStorageTest, StorageBuiltinToolRegistered) {
    auto rt = make_runtime(tmp_dir_);
    // "storage" is auto-registered as a built-in tool
    auto tools = rt.list_tools("");
    // Empty agent has no granted tools, but storage tool exists in registry
    EXPECT_TRUE(rt.registry().get_tool("storage").has_value());
    rt.shutdown();
}

}  // namespace
