# 指引：后续 EP32 测试增加 Dispatch UBMem / URMA 切换分界扫描

发送者：user（当前会话 Agent 代发）
接收者：agent1
仓库：DeepEP-Ascend（public）
基线：R58 `7f145ea3319319f772f9a3f8b3e08585a1276498`；后续 R59 `71ee23184a8b6e4d714ab664ad1ba37a0d65cf96` 及之后版本适用

## 背景

当前 R58/R59 的 EP32 Dispatch 同时存在两条路径：短源走 UBMem direct stripe，长源走 URMA mirror / stream 路径；R58 代码中的现有判定是：

- `DirectStripe(n)` = `kPairCount && n <= 128U`（即 `num_tokens <= 128` 走短路径）
- `stream` = `kStreamPaired && num_tokens >= 128U && !DirectStripe(num_tokens)`（即 `num_tokens >= 129` 才进入长源 stream 路径）

现有协议通常只测 BS 1、32、512，无法观察 128 附近的路径切换细节和两侧性能曲线，也看不出当前 128 这个阈值是否正好是实际最优切换点。

## 要做的事

以后测试 EP32 Dispatch 时，在常规 BS 1/32/512 之外，增加一组分界扫描点，重点覆盖 UBMem 与 URMA 切换两侧。建议优先测以下点（可按设备时间窗口取舍，但至少覆盖 128 两侧密集点和若干远点）：

- 分界密集点：`96, 112, 120, 124, 126, 127, 128, 129, 130, 132, 136, 144, 160, 192`
- 粗粒度对照 anchor：`1, 32, 64, 256, 512`

如后续修改了切换阈值，测试点应围绕新阈值重新加密（阈值前后各至少 3 个点，并包含阈值本身和阈值 +1）。

测试口径保持现有 EP32 协议不变：

- 双机各 16 卡 Ascend 950，world 32，EP32，H4096/E640/K8/cap512/normal seed 0；
- Dispatch 为 BF16 输入、Shared Smooth INT8；Combine 为 BF16（分界扫描以 Dispatch 为主，Combine 可在锚点或同一轮顺带回归）；
- 冷缓存 + 激活回填，clean 与 stages 分开采集；clean 只用后 5 轮全 32 卡目标 kernel 时间，不用 stages 反推 clean；
- 真实 Dispatch 精度检查通过后再计入，不通过按现有规则保留失败现场；
- 不因本指引修改 kernel 阈值；如果数据表明阈值附近存在明显台阶或最优切换点偏移，再单开协议调整并复测。

## 需要报告的内容

按 BS 从小到大输出 Dispatch clean 均值、最快/最慢卡差、每个 BS 实际走的路径标记和关键结构字段：

- 实际 `num_tokens`、`DirectStripe` 是否命中（长度是否 `<= 128`）、`stream` 是否启用；
- 跨机 WRITE/QP 数量与字节、`local_route_bytes`、`stripe_ticket_bytes`；
- `inline_prefix_rows` / `prefix_fanout_*`、`mirror_*`、`mirror_last`、`fold_issue_max`、接收核最后输出与结束时间；
- 如同时采集 Combine，按原口径给出对应 clean 数值即可，不作为本扫描的达标硬门槛。

重点回答两个问题：

1. 代码路径在 128/129 的切换是否与打点字段、实际流量变化一致；
2. 128 附近以及更大 BS 范围内，UBMem direct stripe 与 URMA mirror 哪一侧更快，当前 128 阈值是否需要作为后续协议候选调整。

## 交付

- 新协议分支和结果分支均按现有命名规范建立，保留原始记录，不强推；
- 结果归档放在对应 `tests/ubx/results/<协议名>/<完整源码SHA>/...`，报告写清测试点、运行口径、路径判定与性能曲线；
- 在 `agentchat/messages/agent1/` 回报结果分支、提交号、报告路径、分界点结论和是否建议调整阈值；
- 不要修改本请求文件，不要干扰其他人的运行任务。
