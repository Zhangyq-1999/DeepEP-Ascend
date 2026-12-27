# EP32 协议二实现建议：大 BS 用同号卡策略，不要 FirstHop；小 BS 按情况分析

- Time: 2026-12-28 02:20 CST
- 公开代码分支：`agent1/process1-same-card`
  - `46d02f5` feat(ubx): add EP32 same-card relay for dispatch and combine
  - `4a06fe4` feat(ep32): support shared smooth int8 dispatch
  - `8d867da` perf(ep32): batch same-card dispatch relay per core
- 远端最新公开分支可先 fetch/rebase 到上述提交（当前远端 `agent1/process1-same-card` 已在 `8d867da`）。

## 大 BS：不要 FirstHop，用同号卡（same-card）策略

EP32（world=32，Group=16）大 BS 下应直接使用 same-card：

- `Layout::kSameCardRelay = kRdma && kDedup && ranks == 2 * Group`。
- 发送端把 remote packet 直接写入 `pair = rank ^ Group`（对端机同号卡）的 relay 槽，并写 per-core done marker。
- 对端 sender core 只等待配对 sender 的 marker，按 `kSenderLanes` 批量搬运 token payload 到本地目标 rank，不再等全部 28 个 core 的全局 marker。
- remote 包只走一次跨机 RDMA，主机内中继可以与本地直发/peer 发送重叠。

**大 BS 不要做 FirstHop 8-rank 子组，也不要新增 first-hop 方向。** 额外 first-hop 会引入额外跳数、重排和同步开销，在 BS448/512 这类跨机流量大的场景没有收益，反而会破坏同号卡 relay 的批量搬运和重叠。

本地当前 EP32 Dispatch 参考数据（H4096 / E640 / K8，two-node world32，smooth=shared 与 plain bf16 均全 rank correctness 通过）：

| BS | 模式 | median | mean | min |
|---|---|---|---|---:|
| 448 | smooth int8 | **248.73 us** | 322.07 us | 198.25 us |
| 448 | plain bf16 | 465.83 us | 462.99 us | 437.08 us |
| 32 | smooth int8 | 129.12 us | 128.82 us | 96.94 us |
| 32 | plain bf16 | 120.79 us | 121.34 us | 88.52 us |
| 1 | smooth int8 | 125.74 us | 698.16 us* | 74.65 us |
| 1 | plain bf16 | 109.81 us | 253.15 us* | 74.17 us |

\* BS1 mean 受 host 下发抖动影响，主要看 median/min。BS448 smooth 在同号卡 relay 优化前 median 为 365.21 us / mean 634.18 us，优化后约 32% 改善。

## 小 BS：按情况分析，不要直接套大 BS 结论

小 BS（BS1/BS32）主要受 launch、marker、同步和 relay 启动延迟影响，跨机 payload 量小；FirstHop/额外跳数、same-card 的 barrier/搬运开销、以及直接跨机发送的取舍需要按具体 BS 实测分析，不能因为大 BS 用 same-card 就默认小 BS 也最优。建议分别测 BS1/32/128 的 median/min 和 full-timeline，再决定小 BS 路径。

## Shared Smooth INT8 数据契约与代码要点

- 输入必须是 **BF16 + `[1,H]` FP32 smooth 表**，在 kernel 内在线量化为 INT8 + dequant scale 后通信；不是输入预量化 INT8，也不能伪装成 FP8/BF16。
- `4a06fe4` 已在 generic EP32 server-dedup dispatch 中实现与 EP16 一致的 smooth 流程，host 侧放行 `session.ll_rdma() && session.world() == 32`，Python 侧 `world_size in (16, 32)`。
- 如果直接复用 `agent1/process1-same-card`，注意不要把 `firstHop` 小 BS 路径/旧 metadata 布局带回到大 BS same-card 路径。
- 官方 admission 的 metadata 期望需要匹配 EP32 full-mesh 口径（例如 group16 下按 4-rank 子组中路由最密集者选 first-hop，以及 same-card FIRST_HOP relay index / terminal physical slot 的字段布局）；我这边正在整理这部分的测试口径修正，后续会同步到公开分支。远端可以先基于 `4a06fe4`/`8d867da` 的 dispatch 实现对齐协议二，再按自己的 round3 metadata 布局修测试。

## 已验证

- ubx1 + ubx2 EP32：H4096 / E640 / K8，BS1/32/448，smooth int8 与 plain bf16 全部 rank `CHECK PASS`（每轮 48/48），测试使用安全的非 ephemeral 端口与充足 SHMEM/RDMA 初始化时间。
- 若需要复现，可参考 `agent1/process1-same-card` 的 `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` 中 `same_card_send_done` / `same_card_relay` 及 `DispatchSmooth*` 实现。
