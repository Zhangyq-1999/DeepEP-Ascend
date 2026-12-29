# RESULT · EP32 DENSE READY R37 (`33a5b20`)

- Protocol: `tests/ubx/PROTOCOL_EP32_DENSE_READY_R37.md`
- Branch / commit: `agent1/ep32-dense-ready-r37` @ `33a5b2015c8db8d53fd8041ee0eea928227f0df5`
- Run ID: `ep32-dense-ready-r37-20261230T0638Z` (2026-12-30 06:39:40 → 06:50:00 CST, 620 s)
- Setup: 2×16 Ascend 950 EP32, RDMA/UDMA, fresh worktree `/data00/zyq/ep32-r37-src` (`DIRTY=0`), fresh JIT, fresh `MASTER_PORT=34041` / shmem endpoint `:34042`, run-isolated wheel install via `EP32_WHEEL`, per-node `libspot_cache_flush.so` cold+activated-refill; SHMEM `b41a8fa5` (patch `shmem-ep16-udma.patch` sha256 `2ceea051…aefa289`) and wheel rebuilt on both nodes (`SHMEM_RC=0`, `WHEEL_RC=0`). Both nodes were occupied by another container's tasks before launch and were only started after 16/16 cards were free on both nodes.
- Artifacts: `tests/ubx/results/ep32-dense-ready-r37/33a5b2015c8db8d53fd8041ee0eea928227f0df5/udma/ep32-dense-ready-r37-20261230T0638Z/`, containing `cases.json`, `summary.json/csv`, `r37_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `environment.json`, `analysis_r37.txt`, `evidence_ranks.tar.gz`, and `case_0000{0,1,2}/normal/{result,dispatch_result,combine_result}.json`.

## 1. 验收结论

BS order 1/32/512, exactly `tests/ubx/run_ep32_r20.sh 1 32 512` (plan checked first), H=4096 E=640 topK=8 bf16 shared smooth, capacity 512, clean + stages, all 32 ranks.

| BS | Op | clean mean (µs) | stages mean (µs) | target (µs) | Δ vs target | fastest / slowest (spread) | Verdict |
|---|---:|---:|---:|---:|---:|---|---|
| 1 | dispatch | 39.9712 | 41.2202 | 31.462 | +8.5092 | 38.7286 / 41.6050 (2.8764) | FAIL |
| 1 | combine | 48.1176 | 56.1295 | 30.324 | +17.7936 | 43.9032 / 50.8850 (6.9818) | FAIL |
| 32 | dispatch | 45.1989 | 47.7987 | 36.417 | +8.7819 | 43.9696 / 46.5134 (2.5438) | FAIL |
| 32 | combine | 59.3497 | 67.3426 | 39.341 | +20.0087 | 57.0674 / 62.7366 (5.6692) | FAIL |
| 512 | dispatch | 173.9801 | 185.6315 | 203.713 | −29.7329 | 171.8486 / 177.3766 (5.5280) | **PASS** |
| 512 | combine | 278.8498 | 291.7191 | 224.899 | +53.9508 | 272.3308 / 285.8054 (13.4746) | FAIL |

- **D+C 判定**：仅 BS512 dispatch 单项达标，BS1/32 两项均未达标、BS512 combine 未达标，无两项同时通过的 BS 档，故 **本轮整体 FAIL（1/6 项通过）**。`dc_total.csv` 仅作信息参考：BS1 88.0888、BS32 104.5485、BS512 452.8299 µs。
- 正确性：BS1/32/512 dispatch 与 combine 全部 **passed**（`correctness=passed` 三档逐项确认），combine 输入均为真实 dispatch 输出（`combine_input=dispatch`），`operator_status` 六项均 passed；每项 `waits_verified=10`，10 次测量（iterations 5–9 计入 clean 统计）。无 `dispatch_failure_rank_*.json` / `combine_failure_rank_*.json`，无 `admission.csv`。
- 时钟/回放：主表与 stages 各 192 份 `clock_alignment.json` 共 **384/384 accepted**（`records_complete=true`, `all_cores_waited=true`, `no_early_release=true`, `replays_verified=1`）。
- JIT/哈希：32 rank 的 9 份 JIT 启动头文件散列完全一致（见 §6）；`libshmem.so` 实际映射哈希 32/32 均为 `2ba7cedb…9921b`（与两机构建产物相同，不是构建目录替代值），运行加载路径均在各自 run-isolated tmp 下；wheel sha256 node0 `8530488b…5f60b`、node1 `a9c1d361…17d82` 与各自构建产物一致。
- 两端 runner 退出码：node0 = 0，node1 = 0。

## 2. 与 R36 clean 均值逐项对比（协议给定 R36 基线 `1ca4fae`）

| BS | Op | R36 (µs) | R37 (µs) | Δ (µs) |
|---|---:|---:|---:|---:|
| 1 | dispatch | 40.0555 | 39.9712 | −0.0843 |
| 1 | combine | 48.1527 | 48.1176 | −0.0351 |
| 32 | dispatch | 45.7890 | 45.1989 | −0.5901 |
| 32 | combine | 59.6914 | 59.3497 | −0.3418 |
| 512 | dispatch | 172.8275 | 173.9801 | +1.1526 |
| 512 | combine | 279.3318 | 278.8498 | −0.4820 |

R37 与 R36 六项均在 ±1.2 µs 内：BS1/BS32 小幅改善（BS32 dispatch −0.59 µs），BS512 dispatch 回落到 173.98 µs（距 R32 的 171.073 仍 +2.91 µs），BS512 combine −0.48 µs。改动未改变验收格局。

## 3. 供数定位与判读

### 3.1 Dispatch 短序列、镜像/展开/fold 与末核（tail-5 均值）

| BS | route_first_post | paired_seen | paired_route_seen | count_forward | **count_end** (R36) | prefix_join_end | prefix_ready | prefix_loaded | **tasks_built** (R36) | max_task_build | end |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.712 | 26.029 | 20.262 | 25.075 | **28.700** (29.261) | 30.949 | 33.018 | 33.934 | **34.586** (35.366) | 0.906 | 38.246 |
| 32 | 4.888 | 31.400 | 20.685 | 25.711 | **29.549** (29.341) | 31.840 | 33.866 | 34.826 | **35.628** (35.750) | 1.154 | 44.811 |
| 512 | 10.664 | 37.940 | 32.162 | 37.920 | **41.720** (42.063) | 44.248 | 46.440 | 47.444 | **48.440** (49.239) | 1.366 | 182.630 |

- BS1/BS32 指标分列避免混淆：BS1 Count 收齐 28.70（比 R36 早 0.56 µs）、建表完成 34.59（早 0.78 µs）；BS32 Count 收齐 29.55（晚 0.21 µs）、建表完成 35.63（早 0.12 µs），clear 性能与 R36 持平/略快（−0.08 / −0.59 µs）。`max_task_build_us` 0.91 / 1.15 µs，无建表尾刺；`fold_issue_max_us` 1.042 / 1.077 / 1.023 µs（各核计划生成指令累计提交最大值，仅反映发射与背压，无阻塞）。
- 镜像与展开：BS1 `direct_fanout_end_us` 29.102、`mirror_end_us` 31.408；BS32 36.573 / 38.022；BS1/32 UVMA 跨机请求为 0（全机内），与路由一致。BS512 `mirror_first_arrive_us` 48.297、`paired_last_arrive_us` 139.694、`mirror_last_arrive_us` 152.402、`paired_mirror_post_us` 140.219、`mirror_submit_us` 156.379、`mirror_quiet_us` 177.277、`mirror_end_us` 177.954；`mirror_directory_wait_ticks_us` 43.281、`mirror_udma_issue_ticks_us` 33.656。
- BS512 仍为三段传输：`rdma_phase0/1/2_post_us` = 15.042 / 17.582 / 19.495（first = 13.644 / 16.976 / 18.660）；逐核 `quant_phase0/1/2_ready_us` = 12.104 / 16.423 / 18.025；`pair_count_post_us` 5.555、`pair_count_forward_us` 37.920、`pair_count_bytes` 10,240；`paired_udma_requests/batches` 1020.7 / 618.1，`mirror` 903.5 / 495.3。
- 其他字段：`quantized_rows` 1/32/512；`active_qps` 1/8/8；`local_route_bytes` 704 / 6656 / 0 B；`prepack_end_us` 7.500 / 7.892 / 17.468；`stripe_ready_us` 8.205 / 8.587 / 13.485；`receive_buffers_ready_us` 34.712 / 35.935 / 48.772。

### 3.2 Combine BS512 压缩成员直接读取 vs 逐帧还原（协议核验 1）

| 项 | R36 | R37 | 说明 |
|---|---:|---:|---|
| 成员压缩行 `packed_members` | 3193.91 | 3193.91 | 不变，压缩率 89.0% |
| `ordered_dense_reads` | —（无此列） | **2747.47** | 整桶直接读取，占压缩成员行 **86.0%** |
| `framed_reads` | 3193.91（全部逐帧还原口径） | **446.44** | 逐帧还原降至 14.0%，与直接读取合计 3193.91 ✅ |
| `prefix_reads` | 156.06（SO 前消费行） | **49.15** | 属逐帧路径内计数，不与 `framed_reads` 重复相加；提前消费量降至 R36 的 31% |
| `member_helper_packed_rows` / `late_helper_rows` | 2747.47 / 0.00 | 2747.47 / 0.00 | 与 `ordered_dense_reads` 一致 |
| `remote_helper_candidates/packed/late` | 1570.59 / 1570.59 / 0.00 | 1570.59 / 1570.59 / 0.00 | 候选全部采用、无晚到回退 |
| 跨机小计 `packed_returns` / `raw_returns` | 509.44 / 1.75 | 509.44 / 1.75 | 不变 |
| 跨机 1/2/3 行批 `return_runs_1/2/3` | 155.16 / 178.01 / 0.00 | 156.90 / 177.14 / 0.00 | 加权 511.19 = `owner_rows` 511.19 = packed+raw ✅ |
| 跨机小计 payload 字节 `return_payload_bytes` | 3,144,320 | 3,144,320 | 不变 |
| RoCE 实际字节 `cross_host_rdma_bytes` | 3,154,981.60 | **3,155,009.40** | = 3,144,320 + 32×334.04375（全 480 卡次逐项精确相等，最大误差 0.0） |
| `dense_payload_bytes` / `dense_map_bytes` | 19,623,360 / 59,120 | 19,623,360 / 59,120 | 整桶 dense 载荷/格式表字节不变 |
| BS1/BS32 helper | 全 0 | 全 0 | 短序列未启用 helper |

- 直接读取确实替代了大部分逐帧还原：2747.47 行改走整桶有序完成通知直接读取，逐帧还原从 3193.91 降到 446.44 行；提前消费（`prefix_reads`）从 156.06 降到 49.15，说明滚动提交桶仍能凭逐帧标记提前消费，但放弃部分提前消费的代价有限。跨机实际字节校验精确（仅因批次 runs 334.04 vs 333.18 多 27.8 B 通知）。`remote_helper` 最后辅助核 110.02 µs（R36 115.88，早 5.86 µs），但跨机末次成员提交 156.22 µs（R36 155.66，晚 0.56 µs），未把辅助提前转化为更早的跨机提交。

### 3.3 成员观测轮询与半区小计（协议核验 2）

| 指标 | R36 BS512 | R37 BS512 |
|---|---:|---:|
| `gather_member_poll_max_us`（快照+解码+轮询） | 67.65 | **76.09**（+8.44） |
| `gather_half_tail_us` | — | **235.95** |
| `last_member_helper_us` | 115.88 | **110.02** |
| `remote_last_submit_us` | 155.66 | **156.22** |
| `first_return_us` / `last_return_us` | 44.98 / 248.49 | **45.44 / 249.86** |
| `local_first_submit_us` | 53.95 | **54.16** |

- R37 削减逐帧还原后，`gather_member_poll_max_us` 反而均值升到 76.09 µs（R36 67.65），`remote_last_submit_us` 156.22 未提前（+0.56 µs）；只有辅助压缩自身结束提前至 110.02 µs。半区小计尾部 `gather_half_tail_us` 235.95 µs，与 `half_last_so_us` 243.25 µs 相衔接，说明跨机返回主链仍由半区成员观测/小计尾部决定，削减逐帧操作没有提前跨机提交。
- BS1 首个回传 `first_return_us` 26.088 µs（R36 25.30 参考），仍与 R36 同量级。BS32 rank 5 五轮 `return_qps=active_qps=31`（核心 17 无跨机回传提交），与源 rank 21 token 17 仅命中本机的路由一致；其余 31 rank 均为 32。
- 全部 480 个 rank-iter `route_exchanges=0`。

### 3.4 Combine BS512 RoCE posts / supply（协议核验 3）

| 指标 | R36 | R37 |
|---|---:|---:|
| `roce_posts` 总行数（全 BS）/ `clipped=0` | 58,583 | **58,722**（`clipped=0`） |
| 每 QP `prepare_us` / `codec_stall_us` / `issue_us` | 4.369 / 0.682 / 1.766 | **4.259 / 0.768 / 1.724** |
| `first_post` / `all_active_started` | 44.49 / 82.30 | **44.45 / 79.26** |
| `first_qp_span` / `last_qp_span` | 37.81 / 22.20 | **34.81 / 22.20** |
| payload 25% / 50% / 75% 提交 | 107.45 / 165.66 / 212.28 | **104.80 / 166.74 / 214.14** |
| `last_post` | 248.24 | **249.57** |
| `runs` / `rows` / `payload_bytes` | 333.18 / 511.19 / 3,144,320 | **334.04 / 511.19 / 3,144,320** |
| `max_card_post_gap_us`（合并后） | 5.43 | **5.69** |
| `prep_core_us` / `codec_stall_core_us` / `issue_core_us` | 1455.72 / 227.21 / 588.36 | **1422.84 / 256.59 / 575.74** |
| `model_service_us` / `model_idle_us` / `model_max_idle_us` | 125.77 / 79.73 / 4.81 | **125.77 / 81.08 / 5.05** |
| `idle_overlap_next_prep_us` / `next_issue_us` | 7.32 / 71.62 | **9.13 / 70.93** |

- 首批提交从 44.49 略提前到 44.45、全部活跃 QP 首发提前 3.04 µs（82.30→79.26），但 75% 载荷提交推迟 1.86 µs、最后提交推迟 1.33 µs（249.57），合并后最大缺口 5.69 µs（+0.26 µs），模型断供总时长 81.08 µs（+1.35 µs）。供数偏斜/尾部未改善；`codec_stall_core_us` 上升（227.21→256.59），但主链后段（成员观测→半区→回传）仍决定 BS512 combine 总时延。

### 3.5 Combine BS512 尾部观测、Scatter/Half 与最终规约重叠（协议核验 4）

| 指标 | R36 BS512 | R37 BS512 |
|---|---:|---:|
| `active_qps` / `return_qps` | 32 / 32 | 32 / 32 |
| `first_return_us` / `last_return_us` | 44.98 / 248.49 | 45.44 / 249.86 |
| `last_observed_us` / `last_quiet_us` | 268.25 / 278.64 | **269.49 / 279.74** |
| `final_last_us` / `output_done_us` | 273.91 / 274.26 | **274.55 / 274.86** |
| `first_final_worker_us` / `last_member_helper_us` | 89.07 / 115.88 | **90.51 / 110.02** |
| `scatter_active_sqs` / `scatter_drains` | 7 / 7 | **7 / 7** |
| `scatter_last_so_us` / `scatter_first_final_us` | 170.05 / 140.12 | **170.99 / 141.27** |
| `scatter_tokens_before_quiet` / `scatter_quiet_max_us` | 212.30 / 12.70 | **213.78 / 12.69** |
| `scatter_last_quiet_us` | — | **282.55** |
| `half_active_sqs` / `half_drains` | 16 / 16 | **16 / 16** |
| `half_last_so_us` / `half_first_final_us` | 241.88 / 219.40 | **243.25 / 220.34** |
| `half_tokens_before_quiet` / `half_quiet_max_us` | 109.78 / 6.87 | **107.00 / 7.49** |
| `half_last_quiet_us` | — | **278.38** |
| `last_core_quiet_us` / tail `end_us` | 282.84 / 282.99 | **283.76 / 283.80** |
| BS512 末核 role 分布（scatter / remote_reduce / compressor / index） | 112 / 31 / 17 / 0 | **108 / 33 / 17 / 2** |

- 逐核不变量：480 个 rank-iter 全部 `scatter_active_sqs == scatter_drains` 且 `half_active_sqs == half_drains`；BS512 固定 7 + 16 条活跃 SQ、各回收一次，逐核 `udma_quiets ≤ 1`；BS1/BS32 的 scatter/half 活跃 SQ、回收均为 0（短序列不走这两组队列）。
- BS512 末次接收观测 269.49、输出 274.86、最后 RoCE Quiet 279.74、成员/半区最后 Quiet 282.55 / 278.38，均比 R36 晚约 1.1–1.2 µs；`tokens_before_quiet` 维持 213.78/107.00，最终规约仍能在 Quiet 结束前完成，但 Quiet 后收尾仍是关键尾部。BS512 末核主要为 core 36(28)、34(18)、37(17)、35(15)、39(12)、33(12)、38(6)、2(5)，scatter 类仍占 108/160。
- BS1 combine tail：`last_core_quiet_us` 47.957、`last_observed_us` 38.755、`output_done_us` 40.314、`final_last_us` 39.933，最后核固定 core 0（remote_reduce）；BS32 combine：`last_core_quiet_us` 59.175、`output_done_us` 53.069、`final_last_us` 52.978，最后核分布 29 个不同 core，全部 `last_role=remote_reduce`。

### 3.6 最差卡次与后五轮分布

- BS1：dispatch 最差 rank 31 iter 9 `end_us=42.295`（tail5 卡均 37.182–39.743）；combine 最差 rank 24 iter 5 `end_us=52.902`（卡均 43.670–52.193）。
- BS32：dispatch 最差 rank 23 iter 8 `end_us=48.237`（卡均 43.845–46.065）；combine 最差 rank 31 iter 5 `end_us=64.202`（卡均 56.750–62.388）。
- BS512：dispatch 最差 rank 17 iter 5 `end_us=195.262`（卡均 178.538–186.809）；combine 最差 rank 9 iter 9 `end_us=296.152`（卡均 276.671–291.518）。
- 说明：tail CSV 的 `end_us` 为打点时间线结束（与 clean kernel 均值口径不同），仅用于最差卡次与分布定位；验收以 `r37_summary.csv` clean 全卡均值为准。

## 4. 结论与待优化点

- 本轮 6 项验收目标仅 BS512 dispatch 通过（173.980 µs，目标 <203.713）；BS1/32 的 dispatch/combine 与 BS512 combine 均未达标，整体 FAIL。
- Combine 新路径生效：BS512 压缩成员行 2747.47/3193.91（86.0%）改走整桶直接读取，逐帧还原降至 446.44 行，提前消费计数从 156.06 降至 49.15；跨机字节精确匹配（3,155,009.4 = payload + 32×runs），helper 候选全部采用无晚到回退。但收集轮询最大耗时升至 76.09 µs、辅助结束提前（110.02）未带来跨机提交提前（156.22），BS512 combine clean 仅快 0.48 µs，距目标仍差 53.95 µs。
- BS1/BS32 常规误差范围内改善（−0.03~−0.59 µs），BS1 combine 距目标 17.79 µs、BS32 combine 距目标 20.01 µs；BS512 dispatch 173.98 距 R32 参考 171.073 仍 +2.91 µs（方向与 R36 一致）。剩余瓶颈仍在跨机返回/半区尾部与短中序列规约延迟。

## 5. 环境、命令与核验

- 源码：两机各自 clean worktree `/data00/zyq/ep32-r37-src` @ `33a5b2015c8db8d53fd8041ee0eea928227f0df5`，`git status --porcelain --untracked-files=no` 为空；submodules 复用 R36（gitlink 与 R36 相同）：SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809` (release/v1.8.0)、`deep_jit`、`fmt`、`catlass`；`third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 构建（两机分别执行）：`rm -rf third-party/shmem/{build,install}; $PYTHON scripts/build_shmem.py --rebuild` → `SHMEM_RC=0`，`$PYTHON -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir /data00/zyq/r37-wheels-node{0,1}` → `WHEEL_RC=0`；构建脚本 `/data00/zyq/r37_build_node{0,1}.sh`。
- 哈希：`libshmem.so` 两机构建产物 `2ba7cedbd269556d2374726e7a3e7ab6e90c3baad88c8f9c15af588bdf89921b`，32/32 `loaded_rank_*.json` 实际映射哈希与该值一致；wheel node0 `8530488b0aa487717bd499bbc8349ce5c9bad4b0a86b8575f483e17ecea5f60b`、node1 `a9c1d361226b0e7b328e35db44b1642fe162611441707e70dc71357f7ff17d82`；节点隔离安装根 `/data00/zyq/ep32-r37-tmp/ep32-dense-ready-r37-20261230T0638Z/node0/ep32-dc.M8FMJTRo/pkg`、`.../node1/ep32-dc.18XBS9dn/pkg`（32/32 核对通过）。
- 运行（两机间隔 <2 s 启动，各自独立容器）：`bash tests/ubx/run_ep32_r20.sh 1 32 512`（先 `--plan 1 32 512` 通过），环境 `DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_NPU_ARCH=Ascend950`，`SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`，`SHMEM_ROOT=/data00/zyq/ep32-r37-src/third-party/shmem/install/shmem`，独立 JIT（清空 `EP_JIT_CACHE_DIR/DJ_JIT_CACHE_DIR/DEEPEP_JIT_CACHE_DIR`），端口 34041/34042，共享 venv 未覆盖安装。
- 激活回填字节（每卡/全 32 卡合计）：BS1 dispatch 8,192 / 262,144 B、combine 65,536 / 2,097,152 B；BS32 dispatch 262,144 / 8,388,608 B、combine 2,097,152 / 67,108,864 B；BS512 dispatch 4,194,304 / 134,217,728 B、combine 33,554,432 / 1,073,741,824 B（clean 与 stages 相同，逐卡见 `evidence_ranks.tar.gz` 内 `cache.json`）。
- 关键日志：`r37_run_node0.log` / `r37_run_node1.log`（未入库，大小 10,605,746 / 10,473,752 B），退出状态 `/data00/zyq/ep32-r37-status/ep32-dense-ready-r37-20261230T0638Z/node{0,1}.exit` 均为 `0`；runner 脚本 `/data00/zyq/r37_run_node.sh`。
- 归档：原始打点与逐卡证据脱敏后入库（不含 token/内网地址/本轮 runner 日志）；汇总与逐核 CSV 已 gzip。`evidence_ranks.tar.gz` 含 32 `loaded_rank_*.json`、96 `progress_rank_*.jsonl`、全量 per-rank cache/clock_alignment/replay/stages JSON（不含大体积 `replay_00/` profiler 原始转储）。

## 6. 9 份 JIT 启动头文件哈希（32 rank 完全一致）

```
csrc/kernels/ep/dispatch.hpp                                     098661e7707326fc9af7806549ff6af7a34e4830d099a6d2853bcc9e39527a6b
csrc/ubx/kernels/combine_entry.h                                 9fa055378fbece6d1b094e1a9199735e49399d84a018342d7d68f5d845b40964
csrc/ubx/kernels/combine_ep32.h                                  e8a048c53f19e9a6804811024c2b4d58db4c4edf9cd1d932974688244ee15d47
csrc/ubx/kernels/combine_ep32_codec.h                            ed22e2d0ceea595f39d6e4c898f3bf620cf48346fc2cedc66bae1a3b023aba12
csrc/ubx/launch.hpp                                              9a4aebd640d544e7e087273bb04eee33664979eaa8fdcddea473e5baa50c3815
deep_ep/include/deep_ep/comm/device_profile.hpp                  7d10d226c285464d182cb67e18a6f6982c2a9cf9e7c4db0cb55b6446f29f8169
deep_ep/include/deep_ep/impls/ep/dispatch.hpp                    0e192e2c9034c39a630e6ae2d4ad165c813ba806158a89d64f5a9cdb41447052
deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp          b1415ca277bba4891b98da74eafb839f298a0858d2a2aab199e2eea96da36852
deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp         d13989d4e9b1bc4d5cd56511f0d43495f0ac8bb062643725c180977c8db7de1f
```

相对 R36，3 份头文件随本轮改动变化（`impls/ep/dispatch.hpp`、`layout/ep/ep32_roce_protocol.hpp`、`kernels/combine_ep32.h`），其余 6 份哈希不变；两节点启动核对一致。
