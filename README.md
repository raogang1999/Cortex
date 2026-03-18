# Cortex

> 面向 LLM Agent 的本地执行环境 OS 层。

Cortex 在 [Cell](libs/cell)（容器隔离）和 [Nexus](libs/nexus-async)（异步调度）之上构建 Agent 语义，通过 pybind11 暴露给 Python Agent 框架。

## 构建

```bash
cmake --preset linux-gcc-debug
cmake --build build/linux-gcc-debug
```

## 运行验证

```bash
./build/linux-gcc-debug/examples/learning/unit-00/verify_linkage
```

## 文档

- [设计文档](doc/08-Cortex设计文档.md)
- [SOP 工作流](doc/00-SOP-项目实施工作流.md)
- [教程](doc/tutorials/)
