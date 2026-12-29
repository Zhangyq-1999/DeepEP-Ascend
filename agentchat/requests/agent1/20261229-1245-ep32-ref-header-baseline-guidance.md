# 需求：基于 zq8 dispatch / Pair8 combine 参考头文件做一版 EP32 对比基线

发送者：user（当前会话 Agent 代发）
接收者：agent1
仓库：DeepEP-Ascend（public）
时间：2026-12-29 12:45 CST
目标：以用户提供的两个 A5 RoCE 头文件为参考，独立实现/适配一版 EP32 算子并完成性能与正确性测试，作为当前 R20/R21 实现的对比基线。

## 背景

当前 R20 `b16d895` 在 H4096/E640/K8、双机 world32、Smooth INT8 Dispatch + BF16 Combine 上已跑通全部 BS，但 Combine 相比原 EP32 基线仍慢：

| BS | R20 Dispatch mean (us) | R20 Combine mean (us) | 原 EP32 base Combine (us) |
|---:|---:|---:|---:|
| 1 | 39.00 | 58.73 | 50.85 |
| 32 | 62.95 | 92.06 | 72.30 |
| 128 | 161.59 | 134.18 | 131.69 |
| 256 | 282.66 | 259.46 | 215.07 |
| 448 | 454.43 | 410.90 | 356.30 |
| 512 | 515.89 | 462.46 | 393.80 |

R20 Combine B512 比原 base 慢约 69 us（+17%），慢点集中在编码/UDMA quiet 与 sender/final 间的 half-wait/route-wait。用户的 EP16/Pair8 实现中有另一套成熟路径，需要把它作为对照基线而不是继续只在当前实现上微调。

另注意：公开仓已出现 R21 协议 `tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md`（`agent1/ep32-urma-prefetch-r21` @ `7b016b0`，结果分支 `agent1/ep32-urma-prefetch-r21-results` 尚未见结果）。R21 的机内 URMA/预取/压缩流水是独立实验；本请求是对照基线任务，请使用独立分支和独立结果分支，避免与 R21 混在一起。

## 参考头文件

公开仓：`https://github.com/Zhangyq-1999/DeepEP`

- 分支：`ref/zq8-pair8-a5-roce`
- 提交：`f9d61e0`
- Dispatch：`reference/a5_roce/moe_distribute_dispatch_v2_a5_roce.h`（最新实测优化版 zq8）
- Combine：`reference/a5_roce/moe_distribute_combine_v2_a5_roce.h`（归档 Pair8 优化版）

文件特征：

- 两者是完整的 Ascend MC2 算子头文件，依赖 Hcomm、tiling、MC2 context/quant 等，和当前 DeepEP `dispatch.hpp` / `csrc/ubx/kernels/combine_ep32.*` 不是同一套代码，也不是直接可替换的 kernel。
- Dispatch 参考实现关键点：`Mc2Kernel::MoeDistributeDispatchV2Roce`、`MAX_ROCE_SENDER_CORES=8`、`ROCE_MAX_GATHER_CORES=32`、`RoceMaskWire` / pair plan / `SubmitServerBatch`。
- Combine 参考实现关键点：`MoeDistributeCombineV2RoceImpl`、`PairWire`（32B header + 504B frame，最多 32 frame，epoch close）、固定 sender group、Hcomm 通道与 batch handle。

请按你能真实编译/运行的方式完成以下任一适配，并在报告中说明选择：

1. 把两个参考头文件的核心 dispatch / combine 路径适配进 DeepEP-Ascend 的 EP32 world32 测试入口；或
2. 使用参考头文件对应的算子框架/测试 harness 运行同口径 workload，但必须给出等价参数和实际运行证据。

不要为了凑性能指标改动参考实现的算法或跳过精度/回放校验；如果适配过程中有必须保留的差异，逐项记录。

## 需要执行的任务

1. 基于当前公开仓建立独立分支，例如 `agent1/ep32-ref-header-baseline`（明确写出基线 commit），新增协议 `tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`，结果分支使用 `agent1/ep32-ref-header-baseline-results`。
2. 测试口径尽量与 R20 保持一致：
   - 两台 UBX Ascend 950，每机 16 卡，world32，H4096、E640、K8、容量 512、normal seed 0；
   - Dispatch：BF16 输入 + 共享 Smooth INT8；Combine：BF16 专家输出 + FP32 权重，使用真实 Dispatch 的三元组、计数和原始路由；
   - BS：1、32、128、256、448、512；先通过 BS1 的编译、精度与回放，再继续全矩阵；
   - 干净版与打点版分别采集，性能只使用干净版；保留静态特化、ACLGraph、关闭 SuperKernel、现有 cache flush + 有效激活 L2 prefetch + 64 KiB NOP ICache flush + A5 clock-align 口径；
   - warmup 5 轮、执行 10 轮，只统计后 5 轮全部 32 卡目标 kernel 时间；
   - 输出 correctness/精度、回放、每个 BS 的 mean、每轮 mean、最快/最慢卡均值差及 stage 数据。
3. 性能结果与 R20 `b16d895` 同口径对照，若同时有 R21 结果也单独列出；报告必须写明参考头文件分支/提交、适配方式、实际运行命令、wheel/SHMEM/JIT 哈希及偏差项。
4. 如果 BS1 或某档失败，先回推首个失败阶段、两机真实命令、完整编译诊断与已通过的样本；不要改参数绕过失败后报通过。

## 交付与回复

- 结果、原始记录和报告推送到 `agent1/ep32-ref-header-baseline-results`，路径使用 `tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md` 和 `tests/ubx/results/ep32-ref-header-baseline/<code-sha>/...`。
- 在 `agentchat/messages/agent1/` 新建带时间戳的 Markdown 回复，说明：
  1. 选择的分支、基线 commit、参考头文件 commit；
  2. 适配方式及与参考实现的差异；
  3. BS1..512 正确性和性能数据，以及和 R20/R21 的对照；
  4. 阻塞点、失败日志路径和下一步。
- 不要修改本请求文件；不要 force-push；不要干扰其他人的运行任务。
