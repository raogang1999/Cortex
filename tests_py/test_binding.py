"""test_binding.py — pybind11 绑定层测试

测试 cortex_py 模块的类型、枚举、类、异常映射。
"""

import threading
import time

import pytest

import cortex_py


# ── 模块元数据 ──

class TestModuleMeta:
    def test_version(self):
        assert cortex_py.__version__ == "0.1.0"

    def test_module_docstring(self):
        assert "Cortex" in cortex_py.__doc__


# ── 枚举 ──

class TestEnums:
    def test_resource_type_values(self):
        assert cortex_py.ResourceType.Tool is not None
        assert cortex_py.ResourceType.LLM is not None
        assert cortex_py.ResourceType.Tool != cortex_py.ResourceType.LLM

    def test_tool_concurrency_values(self):
        assert cortex_py.ToolConcurrency.Shared is not None
        assert cortex_py.ToolConcurrency.Exclusive is not None


# ── ToolDescriptor ──

class TestToolDescriptor:
    def test_default_construct(self):
        td = cortex_py.ToolDescriptor()
        assert td.name == ""
        assert td.command_template == ""
        assert td.concurrency == cortex_py.ToolConcurrency.Shared

    def test_named_construct(self):
        td = cortex_py.ToolDescriptor("python", "/usr/bin/python3")
        assert td.name == "python"
        assert td.command_template == "/usr/bin/python3"
        assert td.concurrency == cortex_py.ToolConcurrency.Shared

    def test_exclusive_construct(self):
        td = cortex_py.ToolDescriptor(
            "editor", "/usr/bin/vim", cortex_py.ToolConcurrency.Exclusive)
        assert td.concurrency == cortex_py.ToolConcurrency.Exclusive

    def test_readwrite(self):
        td = cortex_py.ToolDescriptor()
        td.name = "bash"
        td.command_template = "/bin/bash"
        assert td.name == "bash"

    def test_repr(self):
        td = cortex_py.ToolDescriptor("test", "/bin/test")
        assert "test" in repr(td)


# ── AgentQuota ──

class TestAgentQuota:
    def test_defaults(self):
        q = cortex_py.AgentQuota()
        assert q.max_concurrent_tools == 4
        assert q.max_concurrent_llm == 2
        assert q.priority == 0

    def test_custom(self):
        q = cortex_py.AgentQuota(
            max_concurrent_tools=8, max_concurrent_llm=4, priority=10)
        assert q.max_concurrent_tools == 8
        assert q.max_concurrent_llm == 4
        assert q.priority == 10

    def test_repr(self):
        q = cortex_py.AgentQuota()
        assert "AgentQuota" in repr(q)


# ── ToolResult ──

class TestToolResult:
    def test_default(self):
        r = cortex_py.ToolResult()
        assert r.exit_code == -1
        assert not r.success()

    def test_readwrite(self):
        r = cortex_py.ToolResult()
        r.agent_id = "coder"
        r.tool_name = "python"
        r.exit_code = 0
        r.stdout_data = "hello"
        assert r.agent_id == "coder"
        assert r.stdout_data == "hello"

    def test_repr(self):
        r = cortex_py.ToolResult()
        r.tool_name = "bash"
        assert "bash" in repr(r)


# ── ToolRegistry ──

class TestToolRegistry:
    def setup_method(self):
        self.reg = cortex_py.ToolRegistry()

    def test_register_and_count(self):
        assert self.reg.tool_count() == 0
        self.reg.register_tool(
            cortex_py.ToolDescriptor("python", "/usr/bin/python3"))
        assert self.reg.tool_count() == 1

    def test_grant_and_check(self):
        self.reg.register_tool(
            cortex_py.ToolDescriptor("bash", "/bin/bash"))
        self.reg.grant("agent_a", "bash")
        assert self.reg.check_access("agent_a", "bash")
        assert not self.reg.check_access("agent_b", "bash")

    def test_revoke(self):
        self.reg.register_tool(
            cortex_py.ToolDescriptor("curl", "/usr/bin/curl"))
        self.reg.grant("a", "curl")
        self.reg.revoke("a", "curl")
        assert not self.reg.check_access("a", "curl")

    def test_list_tools(self):
        self.reg.register_tool(
            cortex_py.ToolDescriptor("t1", "/bin/t1"))
        self.reg.register_tool(
            cortex_py.ToolDescriptor("t2", "/bin/t2"))
        self.reg.grant("x", "t1")
        self.reg.grant("x", "t2")
        tools = sorted(self.reg.list_tools("x"))
        assert tools == ["t1", "t2"]

    def test_unregister(self):
        self.reg.register_tool(
            cortex_py.ToolDescriptor("rm_me", "/bin/rm"))
        self.reg.unregister_tool("rm_me")
        assert self.reg.tool_count() == 0

    def test_repr(self):
        assert "ToolRegistry" in repr(self.reg)


# ── Runtime ──

class TestRuntime:
    def test_basic_workflow(self):
        rt = cortex_py.Runtime()
        rt.register_tool(
            cortex_py.ToolDescriptor("python", "/usr/bin/python3"))
        rt.grant_tool("coder", "python")
        assert rt.check_tool_access("coder", "python")
        assert rt.list_tools("coder") == ["python"]

    def test_custom_config(self):
        cfg = cortex_py.RuntimeConfig()
        cfg.thread_pool_size = 8
        rt = cortex_py.Runtime(cfg)
        assert repr(rt) == "<cortex.Runtime>"

    def test_revoke(self):
        rt = cortex_py.Runtime()
        rt.register_tool(cortex_py.ToolDescriptor("x", "/x"))
        rt.grant_tool("a", "x")
        rt.revoke_tool("a", "x")
        assert not rt.check_tool_access("a", "x")


# ── 异常映射 ──

class TestExceptions:
    def test_tool_not_found(self):
        reg = cortex_py.ToolRegistry()
        with pytest.raises(cortex_py.ToolNotFoundError, match="not found"):
            reg.grant("a", "nonexistent")

    def test_tool_not_found_is_cortex_error(self):
        reg = cortex_py.ToolRegistry()
        with pytest.raises(cortex_py.CortexError):
            reg.grant("a", "nonexistent")

    def test_cortex_error_is_runtime_error(self):
        reg = cortex_py.ToolRegistry()
        with pytest.raises(RuntimeError):
            reg.grant("a", "nonexistent")

    def test_exception_hierarchy(self):
        """验证异常层次：ToolNotFoundError → CortexError → RuntimeError"""
        assert issubclass(cortex_py.ToolNotFoundError,
                          cortex_py.CortexError)
        assert issubclass(cortex_py.CortexError, RuntimeError)

    def test_all_exception_types_exist(self):
        for name in ["CortexError", "AccessDeniedError",
                     "ToolNotFoundError", "QuotaTimeoutError",
                     "AgentNotRegisteredError", "ToolConflictError"]:
            assert hasattr(cortex_py, name)


# ── GIL 释放 ──

class TestGIL:
    def test_gil_released_during_cpp_work(self):
        """验证 C++ 方法释放 GIL，允许 Python 线程并行"""
        results = []

        def py_work():
            start = time.monotonic()
            sum(range(5_000_000))
            results.append(("py", time.monotonic() - start))

        def cpp_work():
            start = time.monotonic()
            cortex_py._test_gil_release(100)
            results.append(("cpp", time.monotonic() - start))

        # 串行
        cpp_work()
        py_work()
        serial = sum(r[1] for r in results)

        # 并行
        results.clear()
        t1 = threading.Thread(target=cpp_work)
        t2 = threading.Thread(target=py_work)
        start = time.monotonic()
        t1.start(); t2.start()
        t1.join(); t2.join()
        parallel = time.monotonic() - start

        speedup = serial / parallel
        assert speedup > 1.2, f"GIL not released: speedup={speedup:.2f}x"


# ── Phase 3: ToolRequest 绑定 ──

class TestToolRequest:
    def test_default_construct(self):
        req = cortex_py.ToolRequest()
        assert req.agent_id == ""
        assert req.tool_name == ""
        assert req.command == ""

    def test_named_construct(self):
        req = cortex_py.ToolRequest(
            agent_id="coder",
            tool_name="python",
            command="/usr/bin/python3",
            args=["-c", "print('hi')"],
            timeout_ms=5000,
        )
        assert req.agent_id == "coder"
        assert req.tool_name == "python"
        assert req.args == ["-c", "print('hi')"]

    def test_repr(self):
        req = cortex_py.ToolRequest("a", "t", "/bin/t")
        assert "ToolRequest" in repr(req)


# ── Phase 3: Runtime 准入管理绑定 ──

class TestRuntimeAdmission:
    def setup_method(self):
        cfg = cortex_py.RuntimeConfig()
        cfg.global_tool_limit = 4
        cfg.global_llm_limit = 2
        self.rt = cortex_py.Runtime(cfg)

    def test_register_and_query(self):
        self.rt.register_agent("a", cortex_py.AgentQuota(2, 1, 0))
        # 注册后 queue_depth 应为 0
        assert self.rt.admission_queue_depth() == 0

    def test_acquire_and_release_slot(self):
        self.rt.register_agent("a", cortex_py.AgentQuota(2, 1, 0))
        ok = self.rt.acquire_slot("a", cortex_py.ResourceType.Tool)
        assert ok is True
        # active count > 0 (via admission, not executor)
        self.rt.release_slot("a", cortex_py.ResourceType.Tool)

    def test_unregistered_agent_raises(self):
        with pytest.raises(cortex_py.AgentNotRegisteredError):
            self.rt.acquire_slot("ghost", cortex_py.ResourceType.Tool)

    def test_active_tool_count(self):
        assert self.rt.active_tool_count() == 0

    def test_unregister_agent(self):
        self.rt.register_agent("a")
        self.rt.unregister_agent("a")
        with pytest.raises(cortex_py.AgentNotRegisteredError):
            self.rt.acquire_slot("a", cortex_py.ResourceType.Tool)


# ── Phase 3: Runtime exec_tool 异常路径 ──

class TestRuntimeExecToolErrors:
    def setup_method(self):
        self.rt = cortex_py.Runtime()
        self.rt.register_tool(
            cortex_py.ToolDescriptor("python", "/usr/bin/python3"))
        self.rt.register_agent("coder", cortex_py.AgentQuota(2, 1, 0))

    def test_access_denied(self):
        """未授权 Agent 调用工具 → AccessDeniedError"""
        req = cortex_py.ToolRequest("coder", "python", "/usr/bin/python3")
        with pytest.raises(cortex_py.AccessDeniedError, match="denied"):
            self.rt.exec_tool(req)

    def test_tool_not_found(self):
        """工具未注册 → AccessDeniedError (check_access fails first)"""
        req = cortex_py.ToolRequest("coder", "nonexistent", "/bin/nope")
        with pytest.raises(cortex_py.AccessDeniedError):
            self.rt.exec_tool(req)


# ── Phase 4: AgentStatus 枚举 ──

class TestAgentStatus:
    def test_values(self):
        assert cortex_py.AgentStatus.Registered is not None
        assert cortex_py.AgentStatus.Active is not None
        assert cortex_py.AgentStatus.Frozen is not None
        assert cortex_py.AgentStatus.Terminated is not None


# ── Phase 4: AgentState ──

class TestAgentState:
    def test_get_state(self):
        rt = cortex_py.Runtime()
        rt.register_agent("coder")
        state = rt.get_agent_state("coder")
        assert state is not None
        assert state.agent_id == "coder"
        assert state.status == cortex_py.AgentStatus.Registered
        assert state.total_tool_calls == 0

    def test_get_state_nonexistent(self):
        rt = cortex_py.Runtime()
        state = rt.get_agent_state("ghost")
        assert state is None

    def test_list_agents(self):
        rt = cortex_py.Runtime()
        rt.register_agent("a")
        rt.register_agent("b")
        agents = sorted(rt.list_agents())
        assert agents == ["a", "b"]

    def test_repr(self):
        rt = cortex_py.Runtime()
        rt.register_agent("coder")
        state = rt.get_agent_state("coder")
        assert "coder" in repr(state)


# ── Phase 4: freeze/unfreeze 状态跟踪 ──

class TestFreezeStateTracking:
    def test_freeze_updates_state(self):
        rt = cortex_py.Runtime()
        rt.register_agent("a")
        rt.freeze_agent("a")
        state = rt.get_agent_state("a")
        assert state.status == cortex_py.AgentStatus.Frozen

    def test_unfreeze_restores_state(self):
        rt = cortex_py.Runtime()
        rt.register_agent("a")
        rt.freeze_agent("a")
        rt.unfreeze_agent("a")
        state = rt.get_agent_state("a")
        assert state.status == cortex_py.AgentStatus.Registered


# ── Phase 4: MetricsSnapshot ──

class TestMetrics:
    def test_initial_metrics(self):
        rt = cortex_py.Runtime()
        m = rt.get_metrics()
        assert m.tools_submitted == 0
        assert m.tools_completed == 0
        assert m.tools_denied == 0

    def test_metrics_track_registration(self):
        rt = cortex_py.Runtime()
        rt.register_agent("a")
        rt.register_agent("b")
        m = rt.get_metrics()
        assert m.agents_registered == 2

    def test_metrics_repr(self):
        rt = cortex_py.Runtime()
        m = rt.get_metrics()
        assert "MetricsSnapshot" in repr(m)


# ── Phase 4: shutdown ──

class TestShutdown:
    def test_is_running(self):
        rt = cortex_py.Runtime()
        assert rt.is_running() is True

    def test_shutdown(self):
        rt = cortex_py.Runtime()
        from datetime import timedelta
        rt.shutdown(timedelta(seconds=1))
        assert rt.is_running() is False

    def test_shutdown_blocks_acquire(self):
        rt = cortex_py.Runtime()
        rt.register_agent("a")
        from datetime import timedelta
        rt.shutdown(timedelta(seconds=1))
        with pytest.raises(cortex_py.CortexError, match="shutting down"):
            rt.acquire_slot("a", cortex_py.ResourceType.Tool)
