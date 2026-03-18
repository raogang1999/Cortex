/// @file acl_demo.cpp
/// @brief Unit 1 实验 1.2 — ACL 权限控制
///
/// 在注册表基础上增加 ACL（Access Control List）层，
/// 演示 grant/revoke/check_access 的完整流程。
///
/// 编译运行：
///   cmake --build build/linux-gcc-debug --target acl_demo
///   ./build/linux-gcc-debug/examples/learning/unit-01/acl_demo
///
/// 预期输出：
///   [Setup]  Registered tools: python, node, bash
///   [Grant]  coder → python ✓
///   [Grant]  coder → node ✓
///   [Grant]  tester → python ✓
///   [Grant]  tester → bash ✓
///   [Check]  coder + python = ALLOWED
///   [Check]  coder + bash = DENIED
///   [Check]  tester + bash = ALLOWED
///   [Revoke] coder → python
///   [Check]  coder + python = DENIED
///   [List]   coder's tools: node

#include <algorithm>
#include <iostream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class RegistryWithACL {
public:
    void register_tool(const std::string& name) {
        std::unique_lock lock(mutex_);
        tools_.insert(name);
    }

    void grant(const std::string& agent, const std::string& tool) {
        std::unique_lock lock(mutex_);
        if (tools_.count(tool) == 0) {
            throw std::runtime_error("Tool '" + tool + "' not registered");
        }
        acl_[agent].insert(tool);
    }

    void revoke(const std::string& agent, const std::string& tool) {
        std::unique_lock lock(mutex_);
        auto it = acl_.find(agent);
        if (it != acl_.end()) {
            it->second.erase(tool);
        }
    }

    bool check_access(const std::string& agent,
                      const std::string& tool) const {
        std::shared_lock lock(mutex_);
        if (tools_.count(tool) == 0) return false;
        auto it = acl_.find(agent);
        if (it == acl_.end()) return false;
        return it->second.count(tool) > 0;
    }

    std::vector<std::string> list_tools(const std::string& agent) const {
        std::shared_lock lock(mutex_);
        std::vector<std::string> result;
        auto it = acl_.find(agent);
        if (it == acl_.end()) return result;
        for (const auto& t : it->second) {
            if (tools_.count(t) > 0) result.push_back(t);
        }
        std::sort(result.begin(), result.end());
        return result;
    }

private:
    mutable std::shared_mutex mutex_;
    std::unordered_set<std::string> tools_;
    std::unordered_map<std::string, std::unordered_set<std::string>> acl_;
};

int main() {
    RegistryWithACL reg;

    // 注册工具
    reg.register_tool("python");
    reg.register_tool("node");
    reg.register_tool("bash");
    std::cout << "[Setup]  Registered tools: python, node, bash\n";

    // 授权
    reg.grant("coder", "python");
    std::cout << "[Grant]  coder → python ✓\n";
    reg.grant("coder", "node");
    std::cout << "[Grant]  coder → node ✓\n";
    reg.grant("tester", "python");
    std::cout << "[Grant]  tester → python ✓\n";
    reg.grant("tester", "bash");
    std::cout << "[Grant]  tester → bash ✓\n";

    // 权限检查
    auto check = [&](const std::string& agent, const std::string& tool) {
        bool ok = reg.check_access(agent, tool);
        std::cout << "[Check]  " << agent << " + " << tool
                  << " = " << (ok ? "ALLOWED" : "DENIED") << "\n";
    };

    check("coder", "python");   // ALLOWED
    check("coder", "bash");     // DENIED
    check("tester", "bash");    // ALLOWED

    // 撤销
    reg.revoke("coder", "python");
    std::cout << "[Revoke] coder → python\n";
    check("coder", "python");   // DENIED

    // 列出工具
    auto tools = reg.list_tools("coder");
    std::cout << "[List]   coder's tools:";
    for (const auto& t : tools) std::cout << " " << t;
    std::cout << "\n";

    return 0;
}
