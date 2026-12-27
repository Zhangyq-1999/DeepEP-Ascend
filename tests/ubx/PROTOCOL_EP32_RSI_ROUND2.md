# EP32 RSI Round 2 — INT8 Dispatch / BF16 Combine 通信与 L2 诊断

## 回传位置

本协议的代码和结果必须提交到公开仓库
`https://github.com/Zhangyq-1999/DeepEP-Ascend` 的分支
`agent1/ep32-rsi-round2`。

结果目录固定为
`tests/ubx/results/EP32_RSI_ROUND2/<run-id>/`。

结果分支按 case 固定如下。

- direct baseline：`agent1/ep32-rsi-round2`
- 大 BS 两层同号卡：`agent1/ep32-rsi-round2-2x8-same-card`
- 小 BS direct/分片/UBMem 对照：`agent1/ep32-rsi-round2-small-bs`

远端完成每个 case 后，必须把对应结果推回对应公开分支。
不得只推送到私仓结果仓，也不得只在日志中返回数据。

每个结果目录必须包含

- `metadata.json`
- `summary.csv`
- `clean/`
- `stage/`
- `precision/`
- `logs/`

`metadata.json` 必须记录被测代码提交号、Dispatch 代码提交号、路由哈希、缓存口径、world、hidden、experts、topk、BS 列表和是否启用 same-card relay。

## 代码对照

必须保留以下两个通信对照

- Direct baseline：`feat/roce-support` 当前基线
- Same-card relay candidate：公开提交 `46d02f5`，分支 `agent1/process1-same-card`
- Same-card overlap candidate：公开提交 `50eea9f`，已合入本协议分支。它先提交跨机 relay rows，发布 relay 完成标志，再让本地 direct rows 与 relay RDMA 重叠。该版本的 BS448 acceptance 记录为 418.77 us，仍需按本协议的缓存和时钟口径复测。

本协议分支已经包含设备代码，不能只按文档执行。可运行入口为
`tests/ubx/run_ep32_link_microbench.sh`，阶段数据解析为
`tests/ubx/ep32_link_microbench.py`。两者都在公开仓的
`agent1/ep32-rsi-round2` 分支中。

测试结果统一回传到本协议分支，代码提交号写入 `metadata.json`。不能把 relay candidate 的结果直接覆盖 baseline。

## 目标场景

- EP32，world 32，16 卡每机，两机
- Dispatch 输入为 INT8 路径，Combine 输入和输出为 BF16
- H4096、E640、K8、normal 路由
- BS `1 32 128 256 448 512`
- 一次初始化完成全部 BS，不能每个 BS 重新初始化通信资源

量化流程先按 EP16 Smooth INT8 的数据契约检查。当前代码如果在 EP32 Group16 上因 `Shared Smooth INT8 requires EP16 Group4` 拒绝，必须把拒绝原因、代码位置和 `admission.json` 推回结果目录。不能把 FP8 或 BF16 结果伪装成 INT8 结果。

## 固定测试口径

每轮 replay 必须执行以下顺序

1. 用无关数据刷新 L2
2. 用 CMO PREFETCH 把当前有效专家激活回填 L2
3. 用 64 KiB NOP 刷新 ICache
4. 使用时钟同步拉齐所有 rank
5. 在同一 stream 上回放 ACL Graph

配置固定为 StaticKernel 开启、SuperKernel 关闭、warmup 5、运行 10 轮、取后 5 轮全 rank 均值。

同时保留一组不刷缓存的 control，用于计算 cache delta。两组都必须采集 clean 和 stage profile。

## 必须采集的阶段

### Dispatch

- INT8 打包或量化开始、结束
- 首个和最后一个 FM、Clos、RDMA WQE 提交
- 首个和最后一个 DB
- 成员数据首达和末达
- 各链路发送字节、包数和有效带宽
- 每卡 QP 数量，EP32 RDMA 固定至少 8 QP/卡
- 是否存在 same-host RDMA

### Combine

- 专家输入首读和末读
- 成员就绪首达和末达
- DIRECT 首达和末达
- 局部规约首个和最后 token
- 小计回传首达和末达
- 最终规约首个和最后 token
- 输出完成、最后结束核、flag polling 时间
- FM、Clos、RDMA 首次提交到最后接收观测的链路窗口
- 实际发送字节，不用整核耗时反推带宽

## RSI 对照组

A. Direct baseline，INT8 admission 或正式 INT8 路径 + BF16 Combine。

B. 大 BS 两层同号卡。跨机使用 `source ^ 16` 的同号卡中转，机内沿用 Dispatch 的 2×8 分组和同号卡映射，先完成机内局部规约，再将跨机小计回传源卡。机内不再额外做 EP16 大 BS 的 RDMA 分流，每卡至少 8 个跨机 QP。

C. 小 BS 对照。分别测 direct、按 token 分片 direct、UBMem。BS1/32 优先验证 direct 和 UBMem，BS128/256 再比较是否值得启动 URMA。小 BS 不得强行复用大 BS 的两层 relay barrier。

D. 如果 B 在 BS448/512 消除 HNS 多对多 stall，再单独测 B 的 L2 变体，不改变分组、Dispatch handle 或规约顺序。

所有 case 必须由同一轮 Dispatch 生成 handle 后紧接 Combine，记录 Dispatch 和 Combine 的提交顺序、metadata shape、code revision。不能用一套 Dispatch handle 配另一套 Combine 路径。

不能在同一个 case 同时改变 relay、量化、压缩、QP 数和规约分核。每次只改变一个通信因素。

## EP16 迁移重点

优先迁移 EP16 已验证的通信设计，包括 token 级到达判断、MTE/URMA 发送顺序、8-QP 跨机发射、成员和 DIRECT 的依赖掩盖、分片收件布局及细粒度 profiling。先对比 EP32 机内 FM、Clos 和跨机 RDMA 的实际链路窗口，若 EP32 在同等数据量下低于 EP16 对应链路，先修通信供数和下发，不进入量化计算优化。

## 判定规则

- 刷 L2 相比 control 增加超过 5 us 且超过 20%，或 BS1/BS32 增加超过 3 us，必须追加输入、收件区、局部规约结果、完成标记四类缓存分段打点。
- Same-card relay 只有在完整阶段数据和精度检查通过后才能作为大 BS 候选，不能用旧 direct 的 HNS 秒级异常作为正常性能基线。
- INT8 量化计算只有在 profiling 证明通信已不再是主要瓶颈后才进入优化。优先减少 WQE、跨机微突发、队头阻塞和 relay 等待。
- 任何精度、mask、不等长 BS 或连续回放失败都不得合入公开基线。

## 精度和功能

必须验证 Dispatch INT8 payload、scale、source metadata 与 BF16 Combine 输出。保持 FP32 累加顺序和确定性。覆盖 mask、BS 不等长、空路由、连续多轮和 SQ 回绕。EP16 和 EP32 之外的路径不得被修改。
