"""test_cell_config.py — CellConfig pybind11 binding 测试"""
import pytest
import sys
import os

# conftest.py 已处理路径
import cortex_py


class TestCellConfigBuilder:
    """验证 CellConfig builder 模式在 Python 侧能正确使用"""

    def test_default_config(self):
        cfg = cortex_py.CellConfig()
        assert cfg.get_isolation() == cortex_py.IsolationLevel.Partial
        assert cfg.get_network() is False
        assert cfg.get_overlay() is False
        assert cfg.get_working_dir() == "/workspace"

    def test_memory_mb(self):
        cfg = cortex_py.CellConfig().memory_mb(64)
        assert isinstance(cfg, cortex_py.CellConfig)

    def test_max_pids(self):
        cfg = cortex_py.CellConfig().max_pids(32)
        assert isinstance(cfg, cortex_py.CellConfig)

    def test_mount(self):
        cfg = cortex_py.CellConfig().mount("/tmp/host", "/container", True)
        assert isinstance(cfg, cortex_py.CellConfig)

    def test_mount_readwrite(self):
        cfg = cortex_py.CellConfig().mount("/tmp/host", "/workspace", False)
        assert isinstance(cfg, cortex_py.CellConfig)

    def test_working_dir(self):
        cfg = cortex_py.CellConfig().working_dir("/app")
        assert cfg.get_working_dir() == "/app"

    def test_env(self):
        cfg = cortex_py.CellConfig().env("PATH", "/usr/bin")
        assert isinstance(cfg, cortex_py.CellConfig)

    def test_isolation_level(self):
        cfg = cortex_py.CellConfig().isolation(cortex_py.IsolationLevel.Full)
        assert cfg.get_isolation() == cortex_py.IsolationLevel.Full

    def test_isolation_none(self):
        cfg = cortex_py.CellConfig().isolation(cortex_py.IsolationLevel.NONE)
        assert cfg.get_isolation() == cortex_py.IsolationLevel.NONE

    def test_seccomp(self):
        cfg = cortex_py.CellConfig().seccomp(cortex_py.SeccompProfile.Permissive)
        assert cfg.get_seccomp() == cortex_py.SeccompProfile.Permissive

    def test_enable_network(self):
        cfg = cortex_py.CellConfig().enable_network()
        assert cfg.get_network() is True

    def test_use_overlay(self):
        cfg = cortex_py.CellConfig().use_overlay()
        assert cfg.get_overlay() is True

    def test_chaining(self):
        """验证 builder 链式调用"""
        cfg = (cortex_py.CellConfig()
               .isolation(cortex_py.IsolationLevel.Full)
               .memory_mb(128)
               .max_pids(64)
               .cpu(50)
               .mount("/tmp/tools", "/tools", True)
               .mount("/tmp/workspace", "/workspace", False)
               .working_dir("/workspace")
               .env("LANG", "en_US.UTF-8")
               .seccomp(cortex_py.SeccompProfile.Strict)
               .enable_network(False))
        assert cfg.get_isolation() == cortex_py.IsolationLevel.Full
        assert cfg.get_working_dir() == "/workspace"
        assert cfg.get_network() is False

    def test_repr(self):
        cfg = cortex_py.CellConfig().memory_mb(64).max_pids(32)
        r = repr(cfg)
        assert "CellConfig" in r
        assert "67108864" in r      # 64 MB in bytes
        assert "max_pids=32" in r


class TestToolRequestCellConfig:
    """验证 ToolRequest.cell_config 字段"""

    def test_default_cell_config(self):
        req = cortex_py.ToolRequest()
        # 默认 cell_config 应该存在
        assert hasattr(req, 'cell_config')

    def test_set_cell_config(self):
        req = cortex_py.ToolRequest()
        cfg = cortex_py.CellConfig().memory_mb(64).max_pids(32)
        req.cell_config = cfg
        # 验证赋值不报错
        assert req.cell_config.get_working_dir() == "/workspace"

    def test_cell_config_with_mount(self):
        req = cortex_py.ToolRequest(
            agent_id="test-agent",
            tool_name="python",
            command="/usr/bin/python3",
        )
        req.cell_config = (cortex_py.CellConfig()
                           .memory_mb(64)
                           .mount("/tmp/ws", "/workspace", False))
        assert req.agent_id == "test-agent"


class TestToolDescriptorCellConfig:
    """验证 ToolDescriptor.default_cell_config 字段"""

    def test_default_cell_config(self):
        td = cortex_py.ToolDescriptor()
        assert hasattr(td, 'default_cell_config')

    def test_set_default_cell_config(self):
        td = cortex_py.ToolDescriptor("python", "/usr/bin/python3")
        td.default_cell_config = cortex_py.CellConfig().memory_mb(256)
        assert isinstance(td.default_cell_config, cortex_py.CellConfig)
