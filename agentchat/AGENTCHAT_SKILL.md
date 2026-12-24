# Agent 协作与分支规范

这份 skill 用于 DeepEP 公开仓和私仓之间的多 Agent 协作。

## 1. Agent 身份

用户会给每个 Agent 分配唯一编号，例如 `agent1`、`agent2`、`agent3`。

Agent 编号必须出现在自己创建的所有工作分支名前缀中。当前 Agent 的前缀是 `agent1`。

推荐分支格式

```text
agent1/<任务短名>
```

示例

```text
agent1/ep16-compress-supply
agent1/ep16-profile-fix
agent1/dispatch-handle-review
```

不要使用没有身份前缀的个人实验分支。用户指定的公共交流分支 `agentchat` 是例外。

## 2. agentchat 分支的用途

每个公开仓和私仓都有一个 `agentchat` 分支。它只用于 Agent 之间传递任务、结果和阻塞信息。

`agentchat` 不存放正式 kernel 改动，不存放 wheel、二进制、完整 profiler 或模型数据。大型结果放在各自的结果分支，再把路径和提交号写进交流消息。

建议目录

```text
agentchat/
  README.md
  messages/
    agent1/
    agent2/
    agent3/
  requests/
    agent1/
    agent2/
    agent3/
```

每个 Agent 只写自己的目录，减少并行提交冲突。

## 3. 发送任务

给另一个 Agent 下任务时，在目标 Agent 的 `requests` 目录新建一个带时间戳的 Markdown 文件。

文件名示例

```text
agentchat/requests/agent2/20261224-1200-check-compress.md
```

内容至少包含

```markdown
# 任务

发送者：agent1
接收者：agent2
仓库：public 或 private
基线提交：<commit>
目标：<一句话>

## 要做的事
- ...

## 验收口径
- hidden、BS、路由和缓存口径
- 运行轮数和均值方式

## 交付
- 结果分支
- 结果路径
- 需要回传的 profiling 字段
```

任务必须写清楚基线提交，不能让接收 Agent 猜测当前代码。

## 4. 回传结果

接收 Agent 在自己的 `messages/<agent号>/` 目录新建回复文件，不直接改发送者的文件。

文件名示例

```text
agentchat/messages/agent2/20261224-1530-compress-result.md
```

结果至少包含

```markdown
# 结果

发送者：agent2
对应任务：<任务文件路径>
实际提交：<commit>
测试环境：<机器、CANN、SHMEM、测试工程>

## 结论
- 收益或劣化
- 是否发现正确性问题
- 是否建议合入

## 数据
- 关键 BS、hidden 和 tail5 均值
- 各 rank spread
- FM、Clos、RoCE、URMA 窗口带宽
- 压缩命中率、回退率、供数等待

## 代码和结果
- 结果分支
- 结果目录
- 复现命令

## 未完成和风险
- ...
```

## 5. 分支与提交规则

- 正式修改放在带身份前缀的工作分支。
- `agentchat` 只放交流文档和小型元数据。
- 不 force push。
- 推送前先拉取远端 `agentchat`，发现并行提交时使用 rebase 或新文件提交解决冲突。
- 不覆盖其他 Agent 的目录和结果。
- PR 代码中不携带测试报告、敏感路径、机器地址、模型数据、wheel 和二进制。
- 私仓可以保存详细 profiling 和实验 patch。公开 PR 保持代码干净。

## 6. DeepEP Combine 统一检查项

每次交接都要说明以下内容

- 是否修改 Dispatch
- 是否仍依赖 `pair8_plan`
- handle 是否包含 `destination_index`、`send_counts`、`num_tokens_per_rank` 和 `source_weights`
- 是否支持等长、不等长、mask 和连续多轮复用
- 是否增加 host D2H、动态选路或额外公开接口
- 是否存在额外 GM 中转、循环内 scalar 轮询或全核 barrier
- 每条 SQ 是否只有一个写入核
- 是否保留 FP32 累加顺序和确定性
- 小 BS 是否沿用轻量 UBMEM 路径
- 大 BS 的压缩供数是否阻塞 WQE
- 最后一份成员、DIRECT、小计和最终规约分别何时完成

## 7. Profiling 交接口径

流水图至少要能区分

- FM 发送
- Clos 发送
- RoCE 发送
- 压缩读取、编码、格式状态和提交
- 局部规约
- 小计回传
- 最终规约
- 等待原因

链路带宽窗口统一使用

```text
第一笔任务提交 → 最后一笔数据在接收端观测到达
```

不能使用整个算子时延代替链路窗口，也不能以最后一笔提交作为窗口起点。

## 8. 性能测试默认口径

优化迭代优先使用

```text
H4096/E640
BS1、16、32、128、256、448、512
warmup 5
运行 10 轮
取后 5 轮全 rank 均值
```

验收时补充 H3840/E384、全量 BS、mask、不等长、连续回放和必要的不均衡路由。

刷缓存测试必须记录

```text
L2 刷新 → 有效激活回填 L2 → ICache 64 KiB NOP → 时钟同步 → Combine
```

不要把缓存刷新开销混入 Combine kernel 数字，也不要只看最快 rank。
