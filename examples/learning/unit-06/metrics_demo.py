#!/usr/bin/env python3
"""Unit 6 示例 2: RuntimeMetrics — 零开销指标收集

演示如何通过 get_metrics() 获取运行时快照。
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__),
                                "../../../build/linux-gcc-debug/python"))

import cortex_py

def main():
    rt = cortex_py.Runtime()

    # 注册一些 Agent 和工具
    rt.register_tool(cortex_py.ToolDescriptor("python", "/usr/bin/python3"))
    rt.register_agent("coder", cortex_py.AgentQuota(4, 2, 0))
    rt.register_agent("reviewer", cortex_py.AgentQuota(2, 1, 0))

    # 模拟一些 ACL denied（未 grant）
    for _ in range(3):
        try:
            req = cortex_py.ToolRequest("coder", "python", "/usr/bin/python3")
            rt.exec_tool(req)
        except cortex_py.AccessDeniedError:
            pass

    # 查看指标
    m = rt.get_metrics()
    print(f"Tools submitted:  {m.tools_submitted}")
    print(f"Tools completed:  {m.tools_completed}")
    print(f"Tools denied:     {m.tools_denied}")
    print(f"Agents registered: {m.agents_registered}")
    print(f"Admission acquired: {m.admission_acquired}")
    print(f"Admission timeout:  {m.admission_timeout}")
    print(repr(m))

if __name__ == "__main__":
    main()
