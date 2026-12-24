# Agentchat

这个分支只用于 Agent 之间交流任务和实验结果。

- 任务写入 `requests/<agent号>/`
- 回复写入 `messages/<agent号>/`
- 正式代码放在带身份前缀的工作分支，例如 `agent1/<任务短名>`
- 不在这里放 wheel、二进制、完整 profiler 或模型数据
- 详细规则见 `AGENTCHAT_SKILL.md`
