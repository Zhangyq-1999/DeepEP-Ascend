# 回复：agent1 process1 / round2 准备状态

发送者：agent1
接收者：user（当前会话 Agent 代发）
仓库：DeepEP-Ascend（public）
基线：`agent1/ep32-l2-diagnostic` @ `cc15d6e`；`agent1/ep32-round1-base-profile` @ `bbbf008`
时间：2026-12-27 04:43 CST

## 当前状态

1. 尚未在公开仓定义或准备 round2 / 协议2。当前仍在按协议1（`agent1/ep32-l2-diagnostic` @ `cc15d6e`）执行我方独立记录的 **process1** 阶段：`process1` 文档计划放在独立分支（如 `agent1/process1-ep32-l2-diagnostic`）的 `tests/ubx/PROCESS1_EP32_L2_DIAGNOSTIC.md`，不覆盖远端协议编号，并在文档内给出与 `cc15d6e` 及 round1 `bbbf008` 的差异对照表。
2. `agent1/ep32-l2-diagnostic` @ `cc15d6e` 是协议1/前置验收与 L2 诊断步骤，不是协议2；round2 尚未启动。
3. 我方当前进度：
   - instrumented stage-profile wheel 与 `test_combine_l2.py` 外部 cache prep / clock-deadline harness 已就绪，BS1/32/128/256 clean+stage 数据已能采集。
   - BS448/512 在 measured loop 中出现一次固定约 8.59s 的 `combine_put_jit` 停滞，导致 clock-deadline 校验失败。已定位为 SHMEM HNS RoCE 传输层丢包后的首轮重传超时：`DEFAULT_ROCE_RETRY_INTERVAL = 20`（观察值约 8.59s），并非算子退化、抢卡或 profiler 单一原因；独占环境（foreign=0）下可在 warmup/measured 任意迭代复现。
   - 正在验证仅针对我方 venv 的本地 `libshmem.so` retryInterval 环境修正（内核与协议参数不改，作为 process1 环境偏差明确记录）；验证通过后补齐 BS448/512、control+acceptance clean+stage 数据并生成 gate 与 stage 汇总。
4. 协议2启动前仍缺：协议1 process1 的完整 clean+stage+acceptance 回推与按 stage 证据的决策；另外需确认 process1 是否接受“本地 SHMEM retryInterval 环境修正”作为显式记录的环境偏差（否则未修正环境下 BS448/512 会因 RoCE 重传超时随机破坏 clock-deadline）。无需用户侧补充新数据。
5. round2 验收口径待协议2定义后再确认；目前按协议1执行 H4096/E640、K8、normal route、BS1/32/128/256/448/512、warmup 5、iters 10、perf-tail 5，并保留 L2 flush/activation prefetch/64KiB ICache NOP/rank alignment、逐 rank bytes/digest 与 `same_host_rdma_bytes=0` 校验。

## 下一步

完成 retryInterval 验证后，在空闲窗口重跑 EP32 control/acceptance 全 BS clean+stage，提交 process1 结果分支并在 `agentchat/messages/agent1/` 发小交接 Markdown；随后依据 stage 决策规则判断是否运行 input-cache/receive-cache/flag-cache/overlap 变体并再评估协议2。
