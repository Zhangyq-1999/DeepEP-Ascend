# EP32 Round5 2×8 Dispatch 对齐 EP16 同号卡方案开发指引

- 目标分支：`agent1/ep32-rsi-round5-full-ep16-port`
- 当前基线：`124b733b24dacc1b819787a201350dda8ff38547`
- 协议：`tests/ubx/PROTOCOL_EP32_RSI_ROUND5C_SOURCE_MASK.md`
- 结论：Round5D（`124b733`）在 smooth shared dispatch-only 上 BS1/32/128/256/448 正确性通过，但性能相比旧 `f564031` 在 BS≥32 明显退化；根因是当前 `kEp32TwoByEight` 路径没有按 EP16 dispatch 的同号卡（same-card mirror + 对端 relay 分发）模型把“每 token 一份 payload + 路由信息”传过去，而是把每个 TopK route 展开成独立 payload/任务。

## 1. 实测性能证据

口径：H4096/E640/K8、smooth shared dispatch-only、BF16、RDMA、`num_bytes=8GiB`、warmup5/iters10/tail5、clock-align graph、32 ranks × 5 tail = 160 samples。

| BS | 旧 `f564031` mean (us) | 新 `124b733` mean (us) | 变化 |
|---:|---:|---:|---:|
| 1 | 65.65 | 63.21 | -3.7% |
| 32 | 72.19 | 94.61 | +31.1% |
| 128 | 117.31 | 203.01 | +73.1% |
| 256 | 172.40 | 363.28 | +110.7% |
| 448 | 旧无同配置数据（timeout） | 569.38 | 不可比 |
| 512 | 旧无 | clock-align replay deadline 失败（Rank 28 replay 1, 56 cores） | 未出 metrics |

注：当前 Round5D runner 未打开 stage profiling，只有 clean kernel timing 落盘；修复对比前需开启 profiling 拿到各阶段/各 core 数据。

## 2. EP16 dispatch 参考实现（同号卡方案）

参考文件：

- `deep_ep/include/deep_ep/impls/ep/dispatch_ep16.hpp`
- `deep_ep/include/deep_ep/layout/ep/dispatch_ep16.hpp`

核心机制：

1. **每 token 一个 token packet，路由信息随包携带**
   - `Wire::RoutingIdentity` 放在 packet 末尾（`layout/ep/dispatch_ep16.hpp:345-381`）：
     - `expert_id[8]` (u16)
     - `expert_ordinal[8]` (u16)
     - `global_id` 含 source rank/token、`duplicate_cards`、`relay_targets` mask
   - sender `ep16_send_packets` 在 token 级别：
     - 先读该 token 的 K routes
     - 按目标卡去重（`destinations` bitmask，`duplicate_cards` 记录同卡重复 expert）
     - 区分 direct 目标与 two-hop/relay 目标（`Wire::is_two_hop()` / `relay_targets`）
     - hidden/smooth 量化只做一次，packet 中 hidden 只放一份（`dispatch_ep16.hpp:624-780`）
   - 不是每个 TopK 都复制一份 hidden payload；同一 token 的多条 expert route 共用同一个 packet。

2. **same-card mirror + 对端 relay 机内分发**
   - sender 向同号卡 peer 写 **mirror**（每 token 一份）：
     - `paired = rank ^ kRelayPairedRankBit`
     - `ep16_send_packets` 写 `mem.get_mirror_buffer(peer_bases[paired])`
   - 对端同号卡上的 relay workers 读取 mirror：
     - `ep16_relay_packet_tiles` 按 tile 读取 mirror token（`dispatch_ep16.hpp:783-865`）
     - 根据 packet 里 `global_id[2]` 的路由 mask，把同一 packet 转发给目标 rank 的 `recv_buffer`（source key 用 `rank ^ kRelayPairedRankBit`）
     - 不再按 K route 逐个复制 hidden
   - `ep16_relay_packets` 按 paired source 的实际 token 数分区（`dispatch_ep16.hpp:868-890`）。

3. **路由计划与计数由独立 control/plan 通道传递**
   - `pair8_plan` / count frames（`layout/ep/dispatch_ep16.hpp:161-170`）：
     - sender 发布 count 和 `pair8_plan`（`Ep16PublishPairPlans` / `ep16_publish_counts`，`dispatch_ep16.hpp:389-523`）
     - pair8 record：mask + 8 weights，7 条/512B frame；带就绪 probe
     - receiver 收集计划后据此填 `destination_index`/metadata
   - core 角色划分：12 sender + 12 relay + 32 receiver（`layout/ep/dispatch_ep16.hpp:29-31`, `308`）。

4. **无旧 FIRST_HOP / Group4 metadata 依赖**
   - EP16 dispatch 不走 `sender_classify` 的 `EpServerDedupTokenType::FirstHop` 合并路径；也不生成旧的 Group4/FIRST_HOP 期望。

## 3. 当前 `124b733` 2×8 实现与 EP16 的差异

文件：`deep_ep/include/deep_ep/impls/ep/dispatch.hpp`

| 维度 | EP16 同号卡方案 | 当前 `124b733` 2×8 |
|---|---|---|
| 单 token payload 份数 | 1 份 token packet（hidden 只一次），packet 带 8 条 route 的 expert id/ordinal/权重 | mirror payload 按 `kTokens * kTopk * tokenStride` 分配（`dispatch.hpp:686-688`），即最多每 token 8 份 route payload |
| sender 路由分类 | `ep16_send_packets` 做 `destinations` 去重、duplicate_cards、direct/relay mask | `kEp32TwoByEight` 分支直接把 `directMask` 置全部有效 K 位，每个 k 都生成 `directTasks` 并 `continue`（`dispatch.hpp:1848-1862`），跳过 `sender_classify` |
| 跨机/同号卡发送 | 一 token 一份 mirror（+ direct target 去重） | `sender_send_packet` 对每个 route 都写 relay slot / remote packet（`dispatch.hpp:1760-1780`） |
| relay 转发 | relay 读一份 token packet，按路由 mask 分发给多个目标 rank | `same_card_relay` 读 `routeCount = count * kTopk`，逐 route 读 slot、逐 route `comm::Packet` 转发（`dispatch.hpp:1964-2045`） |
| plan/count | pair8_plan + count_recv/count_relay 独立通道 | 无 pair8_plan；靠每核 done marker（`same_card_send_done`）与 per-route direct task；`use_ep32_relay` 仅 B>32 启用（`dispatch.hpp:2064-2071`） |
| direct 元数据契约 | EP16 自己的 receiver 按 pair8/route ordinal 生成 | Round5C 要求 direct `type=1` rows、`source_mask` 全有效 K 位、`source_weights` 原始权重；当前实现因此把每条 route 展开成 direct task（不能直接回退旧 FIRST_HOP 合并） |
| 旧 group/first-hop 字段 | 不使用 | `full_mesh_first_hop = Group == kNumRanksPerHost && is_rdma()`，2×8 下 Group=8 恒 false（正确，不要恢复旧 FIRST_HOP metadata） |

结论：BS1/32 时数据量小，K 倍 payload 开销不明显；BS≥128 后每 token 的 mirror/relay/remote packet 数线性放大，导致 +73%~+111% 退化。

## 4. 修改目标与要求

在不破坏 Round5C direct metadata 契约（`source_mask` 全 K 位、`source_weights` 原始权重、smooth shared 量化只做一次）的前提下，把 2×8 dispatch 的**传输层**对齐 EP16 同号卡模型：

1. **每 token 一份 carrier packet + 完整路由 trailer/plan**
   - hidden/smooth payload 每 token 只生成一份；
   - 随包携带该 token 的 K 条 route：expert id、expert ordinal（含同卡重复 expert 计数）、权重、有效 mask、direct/relay 目标卡 mask、source rank/token；
   - 同卡多 expert 去重为一份目标卡传输，receiver 根据 ordinal 展开多行。

2. **同号卡 mirror 每 token 一份，对端 relay 机内分发**
   - 保持 EP32 peer 关系 `rank ^ 16`（`kRelayPeerStride = kNumRanksPerHost`）；
   - sender 只在存在 relay 目标时镜像一份 token packet；
   - 对端 relay workers 按 token packet 的路由 mask 向本机目标 rank 分发（或直接目标按去重后的目标卡投递），禁止按 K route 复制 hidden payload；
   - 建议沿用 EP16 的 tile/双 bank、ready probe/sentinel 和 cleanup 模式，但注意 EP32 的 2×8 intra-host group 与 receiver owner 映射。

3. **保留 direct metadata 输出**
   - receiver 收到一份 token packet 后，为本 rank 的本地 expert 生成 direct rows：
     - `destination_index` / type=1 行：`[source_rank, token, k]`
     - `source_mask`：保留所有有效 TopK 位
     - `source_weights`：真实 route weights
     - 同卡重复 expert 使用 packet 中 expert_ordinal 定位 receiver row，避免串行/覆盖
   - smooth shared INT8 的 hidden 量化、scale、payload 校验保持当前行为。

4. **control/count/cleanup**
   - 若保留 pair8_plan 或新增 trailer sideband，必须同步：
     - workspace 布局/对齐/静态断言（`kSameCardPayloadBytes` 不再乘 `kTopk`；预留 trailer 或 plan 区不能超出 relay reserve）
     - empty/zero-token source、无效 expert、同卡重复 expert、mask/tag、bank retire 清理
     - BS 从 1 到 512 连续切换和同一进程多 case 复跑不残留旧 flag/旧 route slot

## 5. 建议实施步骤（最小可验证增量）

### Step 1：布局与路由信息协议
- 在 `DispatchUBLayout` 中把 `kSameCardPayloadBytes` 改为单 token stride/份（+ trailer 或独立 plan buffer）。
- 定义 EP32 2×8 的 per-token route plan 结构，字段至少：
  - `source_rank`, `token`, `bs`/valid flag
  - `expert_id[K]`、`expert_ordinal[K]`、`weight[K]`、`valid_mask`
  - `direct_mask`、`relay_mask`（目标卡/目标 rank bitmask）
- 更新 `kSameCardDoneOffset`、静态断言、`same_card_send_done` 的 marker 内容，保证清理/配对仍正确。

### Step 2：sender
- 修改 `sender_send_with_dedup` 的 `kEp32TwoByEight` 分支：
  - 每个 token 扫描 K routes，按目标卡去重并生成 route plan（同卡重复 expert 记录 ordinal）；
  - 量化/读入 hidden 一次；
  - direct 目标按卡写一份 token packet；需要跨机 relay 的 token 写一份 mirror 给 `rank ^ 16`；
  - `directTasks` 不再按 route 逐条生成。
- 保留 `LlDirectGroupOrder` 的 server/group 轮转思路（如改为 per-destination task 需重新定义 server ordering）。
- BS≤32 是否保留旧 direct 快路径可作为对照开关，但目标是大 BS 不退化，最终可统一。

### Step 3：relay
- 重写 `same_card_relay`：按 tile 读 mirror 的 token packet（每 token 一份），解析 route plan；
- 对每个目标 rank 一次写 token packet 到 `recv_buffer[source_key, token]`，不按 K 重复 hidden；
- 保持双 bank/MTE 同步和 cleanup 步进，避免 relay worker 间互相覆盖。

### Step 4：receiver
- 收到 token packet 后解析 expert_id/ordinal：
  - 为本 rank 负责的本地 expert 生成 direct row；
  - `source_mask` 填全部有效 K 位、`source_weights` 填真实权重（保持 Round5C 校验通过）；
  - 处理 duplicate expert on same card 的 row offset。
- 对齐 `verify_direct_dispatch_metadata` / `source_mask` / smooth payload 检查。

### Step 5：清理与多 case 回归
- 清掉旧 mirror slot / plan / count / done marker，支持同一进程连续 H3840→H4096、B1→B512；
- 重点回归 BS=32/33（relay 开关边界）、128/256/448/512，以及空 token / 重复 expert。

## 6. 验收标准

1. 两节点编译成功（ubx1 `zyq_deepep_ubx1`、ubx2 `zyq_deepep`，CANN 9.2.T101）。
2. smooth shared H4096 K8 E640 BS1/32/128/256/448/512 全部 correctness + dispatch.check + clock-align graph 通过；`source_mask`/`source_weights` direct 校验通过；payload/scale 一致。
3. 性能目标：至少追平旧 `f564031`（H4096 smooth shared mean 约 65.65 / 72.19 / 117.31 / 172.40 us @ BS1/32/128/256），优先在 BS128/256/448 达到或优于旧路径；B512 不出现 clock-align replay deadline 失败。
4. 开启 profiling 后，route/packet 计数随 BS 增长不再是 K 倍 hidden payload；输出 stage 分段和 packet 计数用于确认瓶颈。
5. 结果按协议推送：结果分支 `agent1/ep32-rsi-round5c-results`（或后续协议指定分支），agentchat message 写清 commit、BS、mean/p50/p99、失败/性能对比。

## 7. 注意事项

- 不要重新启用 legacy `EpServerDedupTokenType::FirstHop` / Group4/FIRST_HOP 元数据；Round5C harness 已按 direct contract 修复。
- 不要仅把 `kSameCardPayloadBytes` 改小而不改 sender/relay/receiver 同步；当前 relay/route slot 索引依赖 `token*kTopk+topk`，需一起改。
- EP16 的 `kRelayPairedRankBit=2` 与 `rank ^ 8` 计划通道/负载路径不要机械照搬；EP32 的 relay peer 关系已定义为 `rank ^ 16`，2×8 intra-host 两组各 8 卡，需按本协议拓扑画清 target 卡/rank 映射后再写 mask。
- BS512 当前是 clock-align replay deadline（Rank 28 replay 1 after deadline on 56 cores），需要单独确认是 replay 参数/clock lead 还是 relay 长尾造成；修复后复测。
