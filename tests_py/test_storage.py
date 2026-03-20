"""tests_py/test_storage.py — Storage integration tests (Phase 6)

Tests:
  - StorageProxy bindings (types, ingest, query, get, remove)
  - SDK send(type="storage") routing
  - ACL enforcement for storage operations
"""

import asyncio
import tempfile
from pathlib import Path

import numpy as np
import pytest

import cortex_py
from cortex.sdk import CortexClient


def random_vector(dim=64, seed=42):
    rng = np.random.RandomState(seed)
    vec = rng.randn(dim).astype(np.float32)
    vec /= np.linalg.norm(vec)
    return vec.tolist()


@pytest.fixture
def client(tmp_path):
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 4
    cfg.global_llm_limit = 2
    sc = cortex_py.StorageConfig()
    sc.data_dir = str(tmp_path / "storage")
    sc.vector_dimension = 64
    cfg.storage_config = sc
    c = CortexClient(cfg)
    c.runtime.register_agent("bot", cortex_py.AgentQuota(
        max_concurrent_tools=2, max_concurrent_llm=1))
    c.runtime.grant_tool("bot", "storage")
    yield c
    c.shutdown()


@pytest.fixture
def restricted_client(tmp_path):
    """Client where agent does NOT have storage access."""
    cfg = cortex_py.RuntimeConfig()
    sc = cortex_py.StorageConfig()
    sc.data_dir = str(tmp_path / "storage_restricted")
    sc.vector_dimension = 64
    cfg.storage_config = sc
    c = CortexClient(cfg)
    c.runtime.register_agent("bot")
    # NOT granting "storage" tool
    yield c
    c.shutdown()


# ── Binding Types ──

class TestStorageBindingTypes:
    def test_storage_config_defaults(self):
        cfg = cortex_py.StorageConfig()
        assert cfg.vector_dimension == 1024
        assert cfg.data_dir == Path(".")  # empty path converts to PosixPath('.')

    def test_storage_config_set(self):
        cfg = cortex_py.StorageConfig()
        cfg.data_dir = "/tmp/test"
        cfg.vector_dimension = 128
        assert cfg.data_dir == Path("/tmp/test")
        assert cfg.vector_dimension == 128

    def test_storage_hit_defaults(self):
        hit = cortex_py.StorageHit()
        assert hit.id == ""
        assert hit.score == 0.0
        assert hit.path == ""
        assert hit.summary == ""

    def test_storage_config_repr(self):
        cfg = cortex_py.StorageConfig()
        cfg.data_dir = "/data"
        assert "StorageConfig" in repr(cfg)
        assert "/data" in repr(cfg)


# ── Direct C++ Binding Tests ──

class TestStorageBindings:
    def test_ingest_and_exists(self, client):
        client.runtime.storage_ingest("bot", "f1", "/test.txt",
                                      b"hello world", "txt")
        assert client.runtime.storage_exists("f1")

    def test_ingest_with_vector_and_query(self, client):
        vec = random_vector(64, seed=1)
        client.runtime.storage_ingest_with_vector(
            "bot", "doc1", "/docs/cpp.md",
            b"C++ programming guide", vec, "markdown")

        hits = client.runtime.storage_query("bot", vec, 5)
        assert len(hits) >= 1
        assert hits[0].id == "doc1"
        assert hits[0].score > 0.9

    def test_get_content(self, client):
        content = b"retrievable content"
        client.runtime.storage_ingest("bot", "g1", "/get.txt",
                                      content, "txt")
        data = client.runtime.storage_get("bot", "g1")
        assert data == content

    def test_remove(self, client):
        client.runtime.storage_ingest("bot", "r1", "/rm.txt",
                                      b"to remove")
        assert client.runtime.storage_exists("r1")
        client.runtime.storage_remove("bot", "r1")
        assert not client.runtime.storage_exists("r1")

    def test_save(self, client):
        client.runtime.storage_ingest("bot", "s1", "/save.txt",
                                      b"save test")
        client.runtime.storage_save()  # Should not raise


# ── SDK send(type="storage") ──

class TestSDKStorage:
    def test_ingest_action(self, client):
        result = asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="ingest", id="sdk1", path="/sdk.txt",
            content=b"sdk content"))
        assert result["ingested"] is True
        assert result["id"] == "sdk1"

    def test_ingest_with_embedding(self, client):
        vec = random_vector(64, seed=5)
        result = asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="ingest", id="sdk2", path="/sdk2.md",
            content=b"with embedding", embedding=vec))
        assert result["ingested"] is True

    def test_query_action(self, client):
        vec = random_vector(64, seed=10)
        asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="ingest", id="q1", path="/q.txt",
            content=b"query target", embedding=vec))

        result = asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="query", query_vec=vec, k=5))
        assert "hits" in result
        assert len(result["hits"]) >= 1
        assert result["hits"][0]["id"] == "q1"

    def test_get_action(self, client):
        asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="ingest", id="g2", path="/g.txt",
            content=b"get content"))

        result = asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="get", id="g2"))
        assert result["id"] == "g2"
        assert result["content"] == b"get content"

    def test_remove_action(self, client):
        asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="ingest", id="rm2", path="/rm.txt",
            content=b"remove me"))

        result = asyncio.run(client.send(
            type="storage", agent_id="bot",
            action="remove", id="rm2"))
        assert result["removed"] is True
        assert not client.runtime.storage_exists("rm2")

    def test_unknown_action_raises(self, client):
        with pytest.raises(ValueError, match="Unknown storage action"):
            asyncio.run(client.send(
                type="storage", agent_id="bot",
                action="invalid"))


# ── ACL Tests ──

class TestStorageACL:
    def test_acl_blocks_unauthorized(self, restricted_client):
        with pytest.raises(cortex_py.AccessDeniedError):
            restricted_client.runtime.storage_ingest(
                "bot", "f1", "/test.txt", b"secret")

    def test_acl_blocks_query(self, restricted_client):
        vec = random_vector(64)
        with pytest.raises(cortex_py.AccessDeniedError):
            restricted_client.runtime.storage_query("bot", vec, 5)

    def test_acl_blocks_get(self, restricted_client):
        with pytest.raises(cortex_py.AccessDeniedError):
            restricted_client.runtime.storage_get("bot", "f1")

    def test_acl_blocks_remove(self, restricted_client):
        with pytest.raises(cortex_py.AccessDeniedError):
            restricted_client.runtime.storage_remove("bot", "f1")

    def test_sdk_acl_blocks_storage(self, restricted_client):
        with pytest.raises(cortex_py.AccessDeniedError):
            asyncio.run(restricted_client.send(
                type="storage", agent_id="bot",
                action="ingest", id="f1", path="/x.txt",
                content=b"blocked"))

    def test_grant_then_access(self, restricted_client):
        """Grant storage access after initial denial."""
        with pytest.raises(cortex_py.AccessDeniedError):
            restricted_client.runtime.storage_ingest(
                "bot", "f1", "/test.txt", b"data")

        restricted_client.runtime.grant_tool("bot", "storage")
        restricted_client.runtime.storage_ingest(
            "bot", "f1", "/test.txt", b"data")
        assert restricted_client.runtime.storage_exists("f1")

    def test_revoke_removes_access(self, client):
        client.runtime.storage_ingest("bot", "f1", "/test.txt", b"data")
        client.runtime.revoke_tool("bot", "storage")
        with pytest.raises(cortex_py.AccessDeniedError):
            client.runtime.storage_get("bot", "f1")
