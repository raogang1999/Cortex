"""单 Agent 演示 — LangChain Agent 工具调用走 Cortex 隔离管道

运行：
    sudo python3 examples/langchain/single_agent.py

需要：
    - root 权限（Cell 容器需要 namespace/cgroup）
    - OPENAI_API_KEY 环境变量
    - pip install langchain-core langchain-openai
"""

import asyncio
import os
import sys

# 将 python/ 目录加入路径（构建后 cortex_py.so 在 build/ 下）
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../python"))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "../../build/linux-gcc-debug"))

import cortex_py
from cortex.sdk import CortexClient
from cortex.integrations.langchain import create_cortex_tools

from langchain_openai import ChatOpenAI
from langchain.agents import AgentExecutor, create_react_agent
from langchain_core.prompts import PromptTemplate


REACT_PROMPT = PromptTemplate.from_template("""Answer the following questions as best you can.
You have access to the following tools:

{tools}

Use the following format:

Question: the input question you must answer
Thought: you should always think about what to do
Action: the action to take, should be one of [{tool_names}]
Action Input: the input to the action
Observation: the result of the action
... (this Thought/Action/Action Input/Observation can repeat N times)
Thought: I now know the final answer
Final Answer: the final answer to the original input question

Begin!

Question: {input}
Thought:{agent_scratchpad}""")


def main():
    # 1. 初始化 Cortex Runtime
    cfg = cortex_py.RuntimeConfig()
    cfg.global_tool_limit = 8
    cfg.global_llm_limit = 4
    client = CortexClient(cfg)

    # 2. 注册 Agent
    client.runtime.register_agent(
        "coder",
        cortex_py.AgentQuota(max_concurrent_tools=4, max_concurrent_llm=2),
    )

    # 3. 创建工具（bind mount 宿主机 python，工作目录可读写）
    workspace = os.path.expanduser("~/workspace/Agent/Cortex/examples/langchain/workspace")
    os.makedirs(workspace, exist_ok=True)

    tools = create_cortex_tools(client, "coder", [
        {
            "name": "python",
            "command": "/usr/bin/python3",
            "description": "Execute Python code. Input should be valid Python code.",
        },
    ], workspace_path=workspace)

    # 4. 构建 LangChain Agent
    llm = ChatOpenAI(model="gpt-4o-mini", temperature=0)
    agent = create_react_agent(llm, tools, REACT_PROMPT)
    executor = AgentExecutor(agent=agent, tools=tools, verbose=True, max_iterations=5)

    # 5. 运行 — 工具调用自动走 Cortex 容器隔离
    result = executor.invoke({
        "input": "计算斐波那契数列第 20 项，用 Python 实现并打印结果"
    })
    print("\n=== Final Answer ===")
    print(result["output"])

    # 6. 查看 Cortex 指标
    metrics = client.runtime.get_metrics()
    print(f"\n=== Cortex Metrics ===")
    print(f"Tools executed: {metrics.tools_completed}/{metrics.tools_submitted}")
    print(f"Tools failed:   {metrics.tools_failed}")
    print(f"OOM kills:      {metrics.tools_oom}")

    client.shutdown()


if __name__ == "__main__":
    main()
