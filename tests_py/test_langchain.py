"""tests_py/test_langchain.py — CortexTool 单元测试（mock exec_tool，不需要 root）"""

import asyncio
import sys
from unittest.mock import MagicMock, AsyncMock, patch

import pytest

# langchain-core 可能未安装，mock 掉让测试可以独立运行
import unittest.mock as _mock
_fake_base_tool = type("BaseTool", (), {"__init_subclass__": classmethod(lambda cls, **kw: None)})
_fake_lc = _mock.MagicMock()
_fake_lc.tools.BaseTool = _fake_base_tool
sys.modules.setdefault("langchain_core", _fake_lc)
sys.modules.setdefault("langchain_core.tools", _fake_lc.tools)
sys.modules.setdefault("pydantic", _mock.MagicMock())

import cortex_py
from cortex.sdk import CortexClient
from cortex.integrations.langchain import CortexTool, create_cortex_tools


@pytest.fixture
def mock_client():
    """返回一个 mock CortexClient，send(type="tool") 返回成功结果"""
    client = MagicMock(spec=CortexClient)
    client.send = AsyncMock(return_value={
        "exit_code": 0,
        "stdout": "2\n",
        "stderr": "",
        "success": True,
        "oom": False,
        "timeout": False,
    })
    client.register_tool = MagicMock()
    client.grant = MagicMock()
    client.check_access = MagicMock(return_value=True)
    return client


@pytest.fixture
def cortex_tool(mock_client):
    tool = CortexTool.__new__(CortexTool)
    tool.name = "python"
    tool.description = "Execute Python code"
    tool.cortex_client = mock_client
    tool.agent_id = "coder"
    tool.command = "/usr/bin/python3"
    tool.timeout_ms = 30000
    return tool


class TestCortexTool:
    def test_run_success(self, cortex_tool, mock_client):
        result = cortex_tool._run("print(1+1)")
        assert result == "2\n"
        mock_client.send.assert_called_once()
        call_kwargs = mock_client.send.call_args.kwargs
        assert call_kwargs["type"] == "tool"
        assert call_kwargs["agent_id"] == "coder"
        assert call_kwargs["tool_name"] == "python"
        assert "-c" in call_kwargs["args"]
        assert "print(1+1)" in call_kwargs["args"]

    def test_run_oom(self, cortex_tool, mock_client):
        mock_client.send = AsyncMock(return_value={
            "exit_code": -9, "stdout": "", "stderr": "",
            "success": False, "oom": True, "timeout": False,
        })
        result = cortex_tool._run("x = [0]*10**9")
        assert "OOM" in result

    def test_run_timeout(self, cortex_tool, mock_client):
        mock_client.send = AsyncMock(return_value={
            "exit_code": -9, "stdout": "", "stderr": "",
            "success": False, "oom": False, "timeout": True,
        })
        result = cortex_tool._run("import time; time.sleep(999)")
        assert "TIMEOUT" in result

    def test_run_error(self, cortex_tool, mock_client):
        mock_client.send = AsyncMock(return_value={
            "exit_code": 1, "stdout": "", "stderr": "SyntaxError",
            "success": False, "oom": False, "timeout": False,
        })
        result = cortex_tool._run("def (")
        assert "ERROR" in result
        assert "SyntaxError" in result

    def test_arun(self, cortex_tool):
        result = asyncio.run(cortex_tool._arun("print('async')"))
        assert result == "2\n"   # mock 返回固定值

    def test_name_and_description(self, cortex_tool):
        assert cortex_tool.name == "python"
        assert "Python" in cortex_tool.description


def _make_tool(**kwargs):
    """创建一个带属性的 CortexTool 替代品（绕过 pydantic mock 的构造限制）"""
    tool = CortexTool.__new__(CortexTool)
    for k, v in kwargs.items():
        setattr(tool, k, v)
    if not hasattr(tool, "timeout_ms"):
        tool.timeout_ms = 30000
    return tool


class TestCreateCortexTools:
    def test_registers_tools(self, mock_client):
        with patch("cortex.integrations.langchain.CortexTool", side_effect=_make_tool):
            tools = create_cortex_tools(mock_client, "coder", [
                {"name": "python", "command": "/usr/bin/python3"},
                {"name": "bash", "command": "/bin/bash"},
            ])
        assert len(tools) == 2
        assert mock_client.register_tool.call_count == 2
        assert mock_client.grant.call_count == 2

    def test_grants_to_correct_agent(self, mock_client):
        with patch("cortex.integrations.langchain.CortexTool", side_effect=_make_tool):
            create_cortex_tools(mock_client, "coder", [
                {"name": "python", "command": "/usr/bin/python3"},
            ])
        mock_client.grant.assert_called_once_with("coder", "python")

    def test_tool_names(self, mock_client):
        with patch("cortex.integrations.langchain.CortexTool", side_effect=_make_tool):
            tools = create_cortex_tools(mock_client, "coder", [
                {"name": "python", "command": "/usr/bin/python3",
                 "description": "Run Python"},
            ])
        assert tools[0].name == "python"
        assert tools[0].description == "Run Python"
        assert tools[0].agent_id == "coder"

    def test_default_description(self, mock_client):
        with patch("cortex.integrations.langchain.CortexTool", side_effect=_make_tool):
            tools = create_cortex_tools(mock_client, "coder", [
                {"name": "bash", "command": "/bin/bash"},
            ])
        assert "bash" in tools[0].description

    def test_custom_timeout(self, mock_client):
        with patch("cortex.integrations.langchain.CortexTool", side_effect=_make_tool):
            tools = create_cortex_tools(mock_client, "coder", [
                {"name": "python", "command": "/usr/bin/python3",
                 "timeout_ms": 60000},
            ])
        assert tools[0].timeout_ms == 60000

    def test_empty_config(self, mock_client):
        tools = create_cortex_tools(mock_client, "coder", [])
        assert tools == []
