/// @file python/bindings.cpp
/// @brief pybind11 绑定 — 将 Cortex C++ API 暴露给 Python
///
/// 设计原则：
///   1. 最小暴露面 — 只暴露 Python 侧需要的接口
///   2. 异常映射 — C++ CortexError 层次 → Python 异常层次
///   3. GIL 管理 — 纯 C++ 计算的方法释放 GIL

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>           // std::string, std::vector 自动转换
#include <pybind11/stl/filesystem.h> // std::filesystem::path 自动转换
#include <pybind11/chrono.h>        // std::chrono::milliseconds 自动转换

#include <cortex/agent_state_store.hpp>
#include <cortex/errors.hpp>
#include <cortex/metrics.hpp>
#include <cortex/runtime.hpp>
#include <cortex/storage_proxy.hpp>
#include <cortex/tool_registry.hpp>
#include <cortex/types.hpp>

#include <cell/config.hpp>  // CellConfig, IsolationLevel, SeccompProfile

#include <thread>  // for _test_gil_release

namespace py = pybind11;

// ── 异常映射 ──
// 建立 Python 侧的异常层次：
//   cortex_py.CortexError (继承 RuntimeError)
//     ├── cortex_py.AccessDeniedError
//     ├── cortex_py.ToolNotFoundError
//     ├── cortex_py.QuotaTimeoutError
//     ├── cortex_py.AgentNotRegisteredError
//     └── cortex_py.ToolConflictError

static PyObject* s_cortex_error = nullptr;
static PyObject* s_access_denied_error = nullptr;
static PyObject* s_tool_not_found_error = nullptr;
static PyObject* s_quota_timeout_error = nullptr;
static PyObject* s_agent_not_registered_error = nullptr;
static PyObject* s_tool_conflict_error = nullptr;

static void register_exceptions(py::module_& m) {
    s_cortex_error = PyErr_NewException(
        "cortex_py.CortexError", PyExc_RuntimeError, nullptr);
    m.attr("CortexError") = py::handle(s_cortex_error);

    s_access_denied_error = PyErr_NewException(
        "cortex_py.AccessDeniedError", s_cortex_error, nullptr);
    m.attr("AccessDeniedError") = py::handle(s_access_denied_error);

    s_tool_not_found_error = PyErr_NewException(
        "cortex_py.ToolNotFoundError", s_cortex_error, nullptr);
    m.attr("ToolNotFoundError") = py::handle(s_tool_not_found_error);

    s_quota_timeout_error = PyErr_NewException(
        "cortex_py.QuotaTimeoutError", s_cortex_error, nullptr);
    m.attr("QuotaTimeoutError") = py::handle(s_quota_timeout_error);

    s_agent_not_registered_error = PyErr_NewException(
        "cortex_py.AgentNotRegisteredError", s_cortex_error, nullptr);
    m.attr("AgentNotRegisteredError") =
        py::handle(s_agent_not_registered_error);

    s_tool_conflict_error = PyErr_NewException(
        "cortex_py.ToolConflictError", s_cortex_error, nullptr);
    m.attr("ToolConflictError") = py::handle(s_tool_conflict_error);

    // 注册异常翻译器 — 从最具体到最通用
    py::register_exception_translator([](std::exception_ptr p) {
        try {
            if (p) std::rethrow_exception(p);
        } catch (const cortex::AccessDeniedError& e) {
            PyErr_SetString(s_access_denied_error, e.what());
        } catch (const cortex::ToolNotFoundError& e) {
            PyErr_SetString(s_tool_not_found_error, e.what());
        } catch (const cortex::QuotaTimeoutError& e) {
            PyErr_SetString(s_quota_timeout_error, e.what());
        } catch (const cortex::AgentNotRegisteredError& e) {
            PyErr_SetString(s_agent_not_registered_error, e.what());
        } catch (const cortex::ToolConflictError& e) {
            PyErr_SetString(s_tool_conflict_error, e.what());
        } catch (const cortex::CortexError& e) {
            PyErr_SetString(s_cortex_error, e.what());
        }
    });
}

PYBIND11_MODULE(cortex_py, m) {
    m.doc() = "Cortex — Agent local execution runtime (C++ binding)";

    // ── 异常 ──
    register_exceptions(m);

    // ── 枚举 ──
    py::enum_<cortex::ResourceType>(m, "ResourceType")
        .value("Tool", cortex::ResourceType::Tool)
        .value("LLM", cortex::ResourceType::LLM)
        .export_values();

    py::enum_<cortex::ToolConcurrency>(m, "ToolConcurrency")
        .value("Shared", cortex::ToolConcurrency::Shared)
        .value("Exclusive", cortex::ToolConcurrency::Exclusive)
        .export_values();

    py::enum_<cortex::AgentStatus>(m, "AgentStatus")
        .value("Registered", cortex::AgentStatus::Registered)
        .value("Active", cortex::AgentStatus::Active)
        .value("Frozen", cortex::AgentStatus::Frozen)
        .value("Terminated", cortex::AgentStatus::Terminated)
        .export_values();

    // ── Cell 枚举 ──
    py::enum_<cell::IsolationLevel>(m, "IsolationLevel")
        .value("NONE", cell::IsolationLevel::None)
        .value("Partial", cell::IsolationLevel::Partial)
        .value("Full", cell::IsolationLevel::Full)
        .export_values();

    py::enum_<cell::SeccompProfile>(m, "SeccompProfile")
        .value("Disabled", cell::SeccompProfile::Disabled)
        .value("Permissive", cell::SeccompProfile::Permissive)
        .value("Strict", cell::SeccompProfile::Strict)
        .export_values();

    py::enum_<cell::RootlessMode>(m, "RootlessMode")
        .value("ForceOff", cell::RootlessMode::ForceOff)
        .value("ForceOn", cell::RootlessMode::ForceOn)
        .value("Auto", cell::RootlessMode::Auto)
        .export_values();

    // ── CellConfig (Builder 模式) ──
    py::class_<cell::CellConfig>(m, "CellConfig")
        .def(py::init<>())
        .def("isolation", &cell::CellConfig::isolation,
             py::arg("level"), py::return_value_policy::reference)
        .def("memory", &cell::CellConfig::memory,
             py::arg("bytes"), py::return_value_policy::reference)
        .def("memory_mb", &cell::CellConfig::memory_mb,
             py::arg("mb"), py::return_value_policy::reference)
        .def("cpu", &cell::CellConfig::cpu,
             py::arg("percent"), py::return_value_policy::reference)
        .def("max_pids", &cell::CellConfig::max_pids,
             py::arg("n"), py::return_value_policy::reference)
        .def("mount", &cell::CellConfig::mount,
             py::arg("host"), py::arg("container"),
             py::arg("readonly") = true,
             py::return_value_policy::reference)
        .def("working_dir", &cell::CellConfig::working_dir,
             py::arg("dir"), py::return_value_policy::reference)
        .def("env", &cell::CellConfig::env,
             py::arg("key"), py::arg("value"),
             py::return_value_policy::reference)
        .def("seccomp", &cell::CellConfig::seccomp,
             py::arg("profile"), py::return_value_policy::reference)
        .def("rootless", &cell::CellConfig::rootless,
             py::arg("mode"), py::return_value_policy::reference)
        .def("enable_network", &cell::CellConfig::enable_network,
             py::arg("enable") = true, py::return_value_policy::reference)
        .def("use_overlay", &cell::CellConfig::use_overlay,
             py::arg("enable") = true, py::return_value_policy::reference)
        // Getters
        .def("get_isolation", &cell::CellConfig::get_isolation)
        .def("get_working_dir", &cell::CellConfig::get_working_dir)
        .def("get_network", &cell::CellConfig::get_network)
        .def("get_overlay", &cell::CellConfig::get_overlay)
        .def("get_seccomp", &cell::CellConfig::get_seccomp)
        .def("get_rootless", &cell::CellConfig::get_rootless)
        .def("__repr__", [](const cell::CellConfig& c) {
            std::string iso;
            switch (c.get_isolation()) {
                case cell::IsolationLevel::None:    iso = "None"; break;
                case cell::IsolationLevel::Partial: iso = "Partial"; break;
                case cell::IsolationLevel::Full:    iso = "Full"; break;
            }
            auto mem = c.get_resources().memory_bytes;
            auto pids = c.get_resources().max_pids;
            return "<CellConfig isolation=" + iso
                   + " memory=" + std::to_string(mem)
                   + " max_pids=" + std::to_string(pids)
                   + " mounts=" + std::to_string(c.get_mounts().size()) + ">";
        });

    // ── ToolDescriptor ──
    py::class_<cortex::ToolDescriptor>(m, "ToolDescriptor")
        .def(py::init<>())
        .def(py::init([](const std::string& name,
                         const std::string& cmd,
                         cortex::ToolConcurrency conc) {
            cortex::ToolDescriptor td;
            td.name = name;
            td.command_template = cmd;
            td.concurrency = conc;
            return td;
        }), py::arg("name"), py::arg("command_template"),
            py::arg("concurrency") = cortex::ToolConcurrency::Shared)
        .def_readwrite("name", &cortex::ToolDescriptor::name)
        .def_readwrite("command_template",
                       &cortex::ToolDescriptor::command_template)
        .def_readwrite("concurrency", &cortex::ToolDescriptor::concurrency)
        .def_readwrite("default_cell_config",
                       &cortex::ToolDescriptor::default_cell_config)
        .def("__repr__", [](const cortex::ToolDescriptor& td) {
            return "<ToolDescriptor name='" + td.name + "'>";
        });

    // ── AgentQuota ──
    py::class_<cortex::AgentQuota>(m, "AgentQuota")
        .def(py::init<>())
        .def(py::init([](uint32_t tools, uint32_t llm, uint32_t prio) {
            return cortex::AgentQuota{tools, llm, prio};
        }), py::arg("max_concurrent_tools") = 4,
            py::arg("max_concurrent_llm") = 2,
            py::arg("priority") = 0)
        .def_readwrite("max_concurrent_tools",
                       &cortex::AgentQuota::max_concurrent_tools)
        .def_readwrite("max_concurrent_llm",
                       &cortex::AgentQuota::max_concurrent_llm)
        .def_readwrite("priority", &cortex::AgentQuota::priority)
        .def("__repr__", [](const cortex::AgentQuota& q) {
            return "<AgentQuota tools=" + std::to_string(q.max_concurrent_tools)
                   + " llm=" + std::to_string(q.max_concurrent_llm)
                   + " priority=" + std::to_string(q.priority) + ">";
        });

    // ── ToolResult ──
    py::class_<cortex::ToolResult>(m, "ToolResult")
        .def(py::init<>())
        .def_readwrite("agent_id", &cortex::ToolResult::agent_id)
        .def_readwrite("tool_name", &cortex::ToolResult::tool_name)
        .def_readwrite("exit_code", &cortex::ToolResult::exit_code)
        .def_readwrite("stdout_data", &cortex::ToolResult::stdout_data)
        .def_readwrite("stderr_data", &cortex::ToolResult::stderr_data)
        .def("success", &cortex::ToolResult::success)
        .def("oom", &cortex::ToolResult::oom)
        .def("timeout", &cortex::ToolResult::timeout)
        .def("__repr__", [](const cortex::ToolResult& r) {
            return "<ToolResult tool='" + r.tool_name
                   + "' exit_code=" + std::to_string(r.exit_code)
                   + " success=" + (r.success() ? "True" : "False") + ">";
        });

    // ── ToolRequest ──
    py::class_<cortex::ToolRequest>(m, "ToolRequest")
        .def(py::init<>())
        .def(py::init([](const std::string& agent_id,
                         const std::string& tool_name,
                         const std::string& command,
                         std::vector<std::string> args,
                         int timeout_ms) {
            cortex::ToolRequest req;
            req.agent_id = agent_id;
            req.tool_name = tool_name;
            req.command = command;
            req.args = std::move(args);
            req.timeout = std::chrono::milliseconds(timeout_ms);
            return req;
        }), py::arg("agent_id"), py::arg("tool_name"),
            py::arg("command"), py::arg("args") = std::vector<std::string>{},
            py::arg("timeout_ms") = 30000)
        .def_readwrite("agent_id", &cortex::ToolRequest::agent_id)
        .def_readwrite("tool_name", &cortex::ToolRequest::tool_name)
        .def_readwrite("command", &cortex::ToolRequest::command)
        .def_readwrite("args", &cortex::ToolRequest::args)
        .def_readwrite("cell_config", &cortex::ToolRequest::cell_config)
        .def("__repr__", [](const cortex::ToolRequest& r) {
            return "<ToolRequest agent='" + r.agent_id
                   + "' tool='" + r.tool_name + "'>";
        });

    // ── ToolRegistry ──
    py::class_<cortex::ToolRegistry>(m, "ToolRegistry")
        .def(py::init<>())
        .def("register_tool", &cortex::ToolRegistry::register_tool,
             py::arg("tool"),
             py::call_guard<py::gil_scoped_release>())
        .def("unregister_tool", &cortex::ToolRegistry::unregister_tool,
             py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("grant", &cortex::ToolRegistry::grant,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("revoke", &cortex::ToolRegistry::revoke,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("check_access", &cortex::ToolRegistry::check_access,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("list_tools", &cortex::ToolRegistry::list_tools,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        .def("tool_count", &cortex::ToolRegistry::tool_count,
             py::call_guard<py::gil_scoped_release>())
        .def("__repr__", [](const cortex::ToolRegistry& r) {
            return "<ToolRegistry tools=" + std::to_string(r.tool_count())
                   + ">";
        });

    // ── AgentState ──
    py::class_<cortex::AgentState>(m, "AgentState")
        .def(py::init<>())
        .def_readonly("agent_id", &cortex::AgentState::agent_id)
        .def_readonly("status", &cortex::AgentState::status)
        .def_readonly("total_tool_calls", &cortex::AgentState::total_tool_calls)
        .def_readonly("total_tool_time_us", &cortex::AgentState::total_tool_time_us)
        .def("__repr__", [](const cortex::AgentState& s) {
            std::string status_str;
            switch (s.status) {
                case cortex::AgentStatus::Registered: status_str = "Registered"; break;
                case cortex::AgentStatus::Active:     status_str = "Active"; break;
                case cortex::AgentStatus::Frozen:     status_str = "Frozen"; break;
                case cortex::AgentStatus::Terminated:  status_str = "Terminated"; break;
            }
            return "<AgentState id='" + s.agent_id + "' status=" + status_str + ">";
        });

    // ── MetricsSnapshot ──
    py::class_<cortex::RuntimeMetrics::Snapshot>(m, "MetricsSnapshot")
        .def_readonly("tools_submitted", &cortex::RuntimeMetrics::Snapshot::tools_submitted)
        .def_readonly("tools_completed", &cortex::RuntimeMetrics::Snapshot::tools_completed)
        .def_readonly("tools_failed", &cortex::RuntimeMetrics::Snapshot::tools_failed)
        .def_readonly("tools_oom", &cortex::RuntimeMetrics::Snapshot::tools_oom)
        .def_readonly("tools_timeout", &cortex::RuntimeMetrics::Snapshot::tools_timeout)
        .def_readonly("tools_denied", &cortex::RuntimeMetrics::Snapshot::tools_denied)
        .def_readonly("tool_exec_time_us", &cortex::RuntimeMetrics::Snapshot::tool_exec_time_us)
        .def_readonly("admission_acquired", &cortex::RuntimeMetrics::Snapshot::admission_acquired)
        .def_readonly("admission_timeout", &cortex::RuntimeMetrics::Snapshot::admission_timeout)
        .def_readonly("agents_registered", &cortex::RuntimeMetrics::Snapshot::agents_registered)
        .def_readonly("agents_active", &cortex::RuntimeMetrics::Snapshot::agents_active)
        .def_readonly("agents_frozen", &cortex::RuntimeMetrics::Snapshot::agents_frozen)
        .def("__repr__", [](const cortex::RuntimeMetrics::Snapshot& s) {
            return "<MetricsSnapshot submitted=" + std::to_string(s.tools_submitted)
                   + " completed=" + std::to_string(s.tools_completed)
                   + " failed=" + std::to_string(s.tools_failed) + ">";
        });

    // ── RuntimeConfig ──
    py::class_<cortex::RuntimeConfig>(m, "RuntimeConfig")
        .def(py::init<>())
        .def_readwrite("thread_pool_size",
                       &cortex::RuntimeConfig::thread_pool_size)
        .def_readwrite("global_tool_limit",
                       &cortex::RuntimeConfig::global_tool_limit)
        .def_readwrite("global_llm_limit",
                       &cortex::RuntimeConfig::global_llm_limit)
        .def_readwrite("storage_config",
                       &cortex::RuntimeConfig::storage_config);

    // ── StorageConfig (Engram) ──
    py::class_<cortex::StorageConfig>(m, "StorageConfig")
        .def(py::init<>())
        .def_readwrite("data_dir", &cortex::StorageConfig::data_dir)
        .def_readwrite("vector_dimension",
                       &cortex::StorageConfig::vector_dimension)
        .def("__repr__", [](const cortex::StorageConfig& c) {
            return "<StorageConfig data_dir='" + c.data_dir.string()
                   + "' dim=" + std::to_string(c.vector_dimension) + ">";
        });

    // ── StorageHit (query result) ──
    py::class_<cortex::StorageHit>(m, "StorageHit")
        .def(py::init<>())
        .def_readwrite("id", &cortex::StorageHit::id)
        .def_readwrite("score", &cortex::StorageHit::score)
        .def_readwrite("path", &cortex::StorageHit::path)
        .def_readwrite("summary", &cortex::StorageHit::summary)
        .def("__repr__", [](const cortex::StorageHit& h) {
            return "<StorageHit id='" + h.id
                   + "' score=" + std::to_string(h.score) + ">";
        });

    // ── Runtime ──
    py::class_<cortex::Runtime>(m, "Runtime")
        .def(py::init<cortex::RuntimeConfig>(),
             py::arg("config") = cortex::RuntimeConfig{})
        // Phase 1 — 工具管理
        .def("register_tool", &cortex::Runtime::register_tool,
             py::arg("tool"),
             py::call_guard<py::gil_scoped_release>())
        .def("unregister_tool", &cortex::Runtime::unregister_tool,
             py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("grant_tool", &cortex::Runtime::grant_tool,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("revoke_tool", &cortex::Runtime::revoke_tool,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("check_tool_access", &cortex::Runtime::check_tool_access,
             py::arg("agent_id"), py::arg("tool_name"),
             py::call_guard<py::gil_scoped_release>())
        .def("list_tools", &cortex::Runtime::list_tools,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        // Phase 3 — Agent 准入管理
        .def("register_agent", &cortex::Runtime::register_agent,
             py::arg("agent_id"), py::arg("quota") = cortex::AgentQuota{},
             py::call_guard<py::gil_scoped_release>())
        .def("unregister_agent", &cortex::Runtime::unregister_agent,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        .def("acquire_slot", &cortex::Runtime::acquire_slot,
             py::arg("agent_id"), py::arg("type"),
             py::arg("timeout") = std::chrono::milliseconds{5000},
             py::call_guard<py::gil_scoped_release>())
        .def("release_slot", &cortex::Runtime::release_slot,
             py::arg("agent_id"), py::arg("type"),
             py::call_guard<py::gil_scoped_release>())
        // Phase 3 — 工具执行
        .def("exec_tool", &cortex::Runtime::exec_tool,
             py::arg("request"),
             py::call_guard<py::gil_scoped_release>())
        // Phase 3 — 冻结/恢复
        .def("freeze_agent", &cortex::Runtime::freeze_agent,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        .def("unfreeze_agent", &cortex::Runtime::unfreeze_agent,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        // Phase 3 — 查询
        .def("active_tool_count",
             py::overload_cast<>(&cortex::Runtime::active_tool_count, py::const_),
             py::call_guard<py::gil_scoped_release>())
        .def("active_tool_count_for",
             py::overload_cast<const std::string&>(
                 &cortex::Runtime::active_tool_count, py::const_),
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        .def("admission_queue_depth",
             &cortex::Runtime::admission_queue_depth,
             py::call_guard<py::gil_scoped_release>())
        // Phase 4 — 状态管理
        .def("get_agent_state", &cortex::Runtime::get_agent_state,
             py::arg("agent_id"),
             py::call_guard<py::gil_scoped_release>())
        .def("list_agents", &cortex::Runtime::list_agents,
             py::call_guard<py::gil_scoped_release>())
        // Phase 4 — 生命周期
        .def("is_running", &cortex::Runtime::is_running)
        .def("shutdown", &cortex::Runtime::shutdown,
             py::arg("drain_timeout") = std::chrono::seconds{10},
             py::call_guard<py::gil_scoped_release>())
        // Phase 4 — 可观测性
        .def("get_metrics", &cortex::Runtime::get_metrics,
             py::call_guard<py::gil_scoped_release>())
        // Phase 6 — 存储操作 (Engram)
        .def("storage_ingest",
             [](cortex::Runtime& self,
                const std::string& agent_id,
                const std::string& id,
                const std::string& path,
                py::bytes content,
                const std::string& file_type) {
                 py::gil_scoped_release release;
                 std::string data = content;
                 auto span = std::span<const std::byte>(
                     reinterpret_cast<const std::byte*>(data.data()),
                     data.size());
                 self.storage_ingest(agent_id, id, path, span, file_type);
             },
             py::arg("agent_id"), py::arg("id"), py::arg("path"),
             py::arg("content"), py::arg("file_type") = "")
        .def("storage_ingest_with_vector",
             [](cortex::Runtime& self,
                const std::string& agent_id,
                const std::string& id,
                const std::string& path,
                py::bytes content,
                std::vector<float> embedding,
                const std::string& file_type) {
                 py::gil_scoped_release release;
                 std::string data = content;
                 auto content_span = std::span<const std::byte>(
                     reinterpret_cast<const std::byte*>(data.data()),
                     data.size());
                 auto vec_span = std::span<const float>(embedding);
                 self.storage_ingest(agent_id, id, path,
                                     content_span, vec_span, file_type);
             },
             py::arg("agent_id"), py::arg("id"), py::arg("path"),
             py::arg("content"), py::arg("embedding"),
             py::arg("file_type") = "")
        .def("storage_query",
             [](cortex::Runtime& self,
                const std::string& agent_id,
                std::vector<float> query_vec,
                size_t k) {
                 py::gil_scoped_release release;
                 return self.storage_query(
                     agent_id,
                     std::span<const float>(query_vec), k);
             },
             py::arg("agent_id"), py::arg("query_vec"),
             py::arg("k") = 10)
        .def("storage_get",
             [](cortex::Runtime& self,
                const std::string& agent_id,
                const std::string& id) -> py::bytes {
                 std::vector<std::byte> data;
                 {
                     py::gil_scoped_release release;
                     data = self.storage_get(agent_id, id);
                 }
                 return py::bytes(
                     reinterpret_cast<const char*>(data.data()),
                     data.size());
             },
             py::arg("agent_id"), py::arg("id"))
        .def("storage_remove",
             [](cortex::Runtime& self,
                const std::string& agent_id,
                const std::string& id) {
                 py::gil_scoped_release release;
                 self.storage_remove(agent_id, id);
             },
             py::arg("agent_id"), py::arg("id"))
        .def("storage_exists",
             [](cortex::Runtime& self, const std::string& id) {
                 py::gil_scoped_release release;
                 return self.storage_exists(id);
             },
             py::arg("id"))
        .def("storage_save",
             [](cortex::Runtime& self) {
                 py::gil_scoped_release release;
                 self.storage_save();
             })
        .def("__repr__", [](const cortex::Runtime&) {
            return "<cortex.Runtime>";
        });

    // ── 模块版本 ──
    m.attr("__version__") = "0.1.0";

    // ── 测试辅助：验证 GIL 释放 ──
    m.def("_test_gil_release", [](int ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }, py::arg("milliseconds"),
       py::call_guard<py::gil_scoped_release>(),
       "Sleep in C++ with GIL released (test only)");
}
