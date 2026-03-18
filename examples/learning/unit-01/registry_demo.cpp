/// @file registry_demo.cpp
/// @brief Unit 1 实验 1.1 — 线程安全注册表
///
/// 演示如何用 shared_mutex 实现一个线程安全的键值注册表。
/// 这是 ToolRegistry 的简化版本，只有注册和查询功能。
///
/// 编译运行：
///   cmake --build build/linux-gcc-debug --target registry_demo
///   ./build/linux-gcc-debug/examples/learning/unit-01/registry_demo
///
/// 预期输出：
///   [Register] python → /usr/bin/python3
///   [Register] node → /usr/bin/node
///   [Writer]   Registered 100 tools
///   [Reader]   Read 200 times, all OK
///   [Lookup]   python → /usr/bin/python3
///   [Lookup]   bash → not found
///   [Count]    2 tools registered

#include <iostream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>

// 一个最简单的线程安全注册表
class SimpleRegistry {
public:
    void register_item(const std::string& name, const std::string& value) {
        // unique_lock = 写锁，排他访问
        std::unique_lock lock(mutex_);
        items_[name] = value;
    }

    std::optional<std::string> lookup(const std::string& name) const {
        // shared_lock = 读锁，允许多个读者同时访问
        std::shared_lock lock(mutex_);
        auto it = items_.find(name);
        if (it == items_.end()) return std::nullopt;
        return it->second;
    }

    size_t count() const {
        std::shared_lock lock(mutex_);
        return items_.size();
    }

private:
    mutable std::shared_mutex mutex_;  // mutable：允许 const 方法加锁
    std::unordered_map<std::string, std::string> items_;
};

int main() {
    SimpleRegistry reg;

    // 基本操作
    reg.register_item("python", "/usr/bin/python3");
    reg.register_item("node", "/usr/bin/node");
    std::cout << "[Register] python → /usr/bin/python3\n";
    std::cout << "[Register] node → /usr/bin/node\n";

    // 并发读写测试
    std::thread writer([&] {
        for (int i = 0; i < 100; ++i) {
            reg.register_item("tool_" + std::to_string(i),
                              "/path/" + std::to_string(i));
        }
        std::cout << "[Writer]   Registered 100 tools\n";
    });

    std::thread reader([&] {
        for (int i = 0; i < 200; ++i) {
            reg.lookup("python");  // 读操作不会阻塞其他读者
        }
        std::cout << "[Reader]   Read 200 times, all OK\n";
    });

    writer.join();
    reader.join();

    // 查询
    auto py = reg.lookup("python");
    std::cout << "[Lookup]   python → "
              << (py ? *py : "not found") << "\n";

    auto bash = reg.lookup("bash");
    std::cout << "[Lookup]   bash → "
              << (bash ? *bash : "not found") << "\n";

    std::cout << "[Count]    " << reg.count() << " tools registered\n";
    return 0;
}
