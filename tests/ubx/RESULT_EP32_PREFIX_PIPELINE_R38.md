# RESULT · EP32 PREFIX PIPELINE R38 (`9c71ca8`)

- Protocol: `tests/ubx/PROTOCOL_EP32_PREFIX_PIPELINE_R38.md`
- Branch / commit: `agent1/ep32-prefix-pipeline-r38` @ `9c71ca8cddedb7a656edc9bf30c50699c78d50d0`
- Run ID: `ep32-prefix-pipeline-r38-20261230T0736Z` (2026-12-30 07:31:11 → 07:41:35 CST, 624 s)
- Setup: 2×16 Ascend 950 EP32, RDMA/UDMA, fresh worktree `/data00/zyq/ep32-r38-src` (`DIRTY=0`), fresh JIT, fresh `MASTER_PORT=33831` / shmem endpoint `:33832`, run-isolated wheel install via `EP32_WHEEL`, per-node `libspot_cache_flush.so` cold+activated-refill; SHMEM `b41a8fa5` (patch `shmem-ep16-udma.patch` sha256 `2ceea051…aefa289`) and wheel rebuilt on both nodes (`SHMEM_RC=0`, `WHEEL_RC=0`). Only launched after both nodes had 16/16 cards free; port/instance fully isolated from concurrent jobs.
- Artifacts: `tests/ubx/results/ep32-prefix-pipeline-r38/9c71ca8cddedb7a656edc9bf30c50699c78d50d0/udma/ep32-prefix-pipeline-r38-20261230T0736Z/`, containing `cases.json`, `summary.json/csv`, `r38_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `environment.json`, `analysis_r38.txt`, `evidence_ranks.tar.gz`, and `case_0000{0,1,2}/normal/{result,dispatch_result,combine_result}.json`.
- Attempt note: a first attempt (run-id `12292325_qpic7vx1`, tag `…T0725Z`, port 33821) was killed by an external SIGINT during `dispatch.graph.clean` of `case_00000` (dispatch precision check had passed; runner exit 130 on both nodes, no results). It was rerun with a fresh tag/port/JIT tmp; only the complete v2 run is reported below.

## 1. 验收结论

BS order 1/32/512, exactly `tests/ubx/run_ep32_r20.sh 1 32 512` (plan checked first), H=4096 E=640 topK=8 bf16 shared smooth, capacity 512, clean + stages, all 32 ranks.

| BS | Op | clean mean (µs) | stages mean (µs) | target (µs) | Δ vs target | fastest / slowest (spread) | Verdict |
|---|---:|---:|---:|---:|---:|---|---|
| 1 | dispatch | 36.4509 | 39.0338 | 31.462 | +4.9889 | 35.5108 / 37.7358 (2.2250) | FAIL |
| 1 | combine | 48.5789 | 56.1265 | 30.324 | +18.2549 | 45.6468 / 52.0634 (6.4166) | FAIL |
| 32 | dispatch | 44.0124 | 47.4833 | 36.417 | +7.5954 | 43.1342 / 44.8246 (1.6904) | FAIL |
| 32 | combine | 60.1748 | 67.8041 | 39.341 | +20.8338 | 56.7824 / 64.6562 (7.8738) | FAIL |
| 512 | dispatch | 172.4699 | 185.7603 | 203.713 | −31.2431 | 169.1890 / 176.5628 (7.3738) | **PASS** |
| 512 | combine | 275.3304 | 288.6022 | 224.899 | +50.4314 | 269.1902 / 281.3108 (12.1206) | FAIL |

- **D+C 判定**：仅 BS512 dispatch 单项达标，BS1/32 两项均未达标、BS512 combine 未达标，无两项同时通过的 BS 档，故 **本轮整体 FAIL（1/6 项通过）**。`dc_total.csv` 仅作信息参考：BS1 85.0298、BS32 104.1871、BS512 447.8003 µs。
- 正确性：BS1/32/512 dispatch 与 combine 全部 **passed**（`correctness=passed` 三档逐项确认），combine 输入均为真实 dispatch 输出（`combine_input=dispatch`），`operator_status` 六项均 passed；每项 `waits_verified=10`，10 次测量（iterations 5–9 计入 clean 统计）。无 `dispatch_failure_rank_*.json` / `combine_failure_rank_*.json`，无 `admission.csv`。
- 时钟/回放：主表与 stages 各 192 份 `clock_alignment.json` 共 **384/384 accepted**（`records_complete=true`, `all_cores_waited=true`, `no_early_release=true`, `count_outputs_checked=10`, `replays_verified=1`；reanchor 残差最大 1065 cycles，全部 accepted）。
- JIT/哈希：32 rank 的 9 份 JIT 启动头文件散列完全一致（见 §6）；`libshmem.so` 实际映射哈希 32/32 均为 `f321c198…7d26c6`（与两机构建产物相同，不是构建目录替代值），运行加载路径均在各自 run-isolated tmp 下；wheel sha256 node0 `54e688f2…91dc06af`、node1 `037f0174…5b712f96` 与各自构建产物一致。
- 两端 runner 退出码：node0 = 0，node1 = 0。

## 2. 与 R37 clean 均值逐项对比（协议给定 R37 基线 `33a5b20`）

| BS | Op | R37 (µs) | R38 (µs) | Δ (µs) |
|---|---:|---:|---:|---:|
| 1 | dispatch | 39.9712 | 36.4509 | **−3.5203** |
| 1 | combine | 48.1176 | 48.5789 | +0.4613 |
| 32 | dispatch | 45.1989 | 44.0124 | **−1.1865** |
| 32 | combine | 59.3497 | 60.1748 | +0.8251 |
| 512 | dispatch | 173.9801 | 172.4699 | **−1.5102** |
| 512 | combine | 278.8498 | 275.3304 | **−3.5194** |

本轮两项改动均产生了可测效果：Dispatch 短中序列显著受益（BS1 −3.52 µs、BS32 −1.19 µs、BS512 −1.51 µs，BS512 距 R32 的 171.073 从 +2.91 缩至 +1.40 µs）；Combine BS512 预读/半区流水线带来 −3.52 µs，但 BS1/BS32 略微回退（+0.46 / +0.83 µs），且 BS512 combine 距目标仍差 50.43 µs，验收格局未改变。

## 3. 供数定位与判读

### 3.1 Dispatch 前缀合并计数与任务建表（协议核验 1，tail-5 均值）

| 指标 (µs) | BS1 | BS32 | BS512 | R37 (BS1/32/512) |
|---|---:|---:|---:|---:|
| `route_first_post_us` | 4.555 | 4.691 | 10.626 | — |
| `paired_seen_us` | 25.522 | 31.069 | 37.895 | — |
| `pair_count_forward_us` | 24.699 | 25.487 | 37.882 | — |
| `receive_count_end_us` | 27.702 | 28.696 | 41.247 | Count 收齐 28.70 / 29.55 / 41.72 |
| `prefix_join_end_us` | 28.173 | 29.155 | 41.735 | — |
| `prefix_ready_us`（片段全到齐） | 29.017 | 30.073 | 42.694 | — |
| `prefix_loaded_us`（含本核扫描） | 31.216 | 32.548 | 45.466 | — |
| `tasks_built_us` | 31.697 | 33.250 | 46.394 | 34.59 / 35.63 / 48.44 |
| `count_to_tasks_max_us` | **6.412** | **6.650** | **8.893** | 8.00 / 7.88 / 10.43 |
| `ready_to_scan_max_us` | **2.475** | **2.826** | **3.031** | 1.32 / 1.32 / 1.35 |
| `max_task_build_us` | 0.712 | 0.918 | 1.332 | 0.91 / 1.15 / 1.37 |
| `end_us`（打点结尾） | 36.123 | 44.573 | 182.831 | 38.246 / 44.811 / 182.630 |

- 合并计数阶段按预期生效：`count_to_tasks_max_us` 三档分别缩短 **1.59 / 1.23 / 1.54 µs**（接收组一次发布 + UB 内单 warp 整数前缀，省去跨核总数交换）；`tasks_built_us` 三档提前 **2.89 / 2.38 / 2.05 µs**，直接映射到 clean 收益（dispatch clean BS1 −3.52、BS32 −1.19、BS512 −1.51 µs）。
- 代价：`ready_to_scan_max_us` 每档增加约 **1.16 / 1.51 / 1.68 µs**（重复扫描），但远小于同步节省；建表尾刺 `max_task_build_us` ≤1.33 µs，`fold_issue_max_us` 0.943 / 1.122 / 1.017 µs（仅发射与背压，无阻塞）。
- BS512 相对 R32 的 171.073 µs：R38 为 172.4699 µs（+1.397 µs），较 R37（+2.907 µs）收窄。
- 路由/量化/镜像：`quantized_rows` 1 / 32 / 512；`active_qps` 1 / 8 / 8；`local_route_bytes` 704 / 6,656 / 0 B。BS512 仍为三段传输：`pair_count_post_us` 5.938（`pair_count_bytes` 10,240），`rdma_phase0/1/2_post_us` = 15.080 / 17.816 / 19.749（first = 13.853 / 17.239 / 18.955）；`mirror_first_arrive_us` 48.782、`paired_last_arrive_us` 138.449、`mirror_last_arrive_us` 150.783、`paired_mirror_post_us` 138.974、`mirror_submit_us` 155.168、`mirror_quiet_us` 176.404、`mirror_end_us` 177.151；`mirror_directory_wait_ticks_us` 41.660、`mirror_udma_issue_ticks_us` 33.438；`paired_udma_requests/batches` 1020.9 / 618.9，`mirror` 903.5 / 496.3。BS1/32 为机内直发：`direct_fanout_end_us` 28.627 / 36.276、`mirror_end_us` 31.015 / 37.738，跨机 UDMA 请求为 0。
- 其他：`prepack_end_us` 7.291 / 7.753 / 17.516；`stripe_ready_us` 7.996 / 8.487 / 13.405；`receive_buffers_ready_us` 31.822 / 33.360 / 46.478；`rx_last_output_us` 35.358 / 43.770 / 164.545。

### 3.2 Combine 预读（协议核验 1）

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| `owner_prefetches`（每卡每轮） | 0 | 0 | **360.28**（全 160 卡次合计 57,645，卡均 346.0–376.6） |
| `relay_prefetches`（每卡每轮） | 0 | 0 | **289.18**（合计 46,268，卡均 269.8–338.8） |
| `prefetch_ready`（每卡每轮） | 0 | 0 | **382.60**（合计 61,216，卡均 339.0–430.8） |
| 命中比例（`prefetch_ready` / 两类预读总数） | —（均为 0，符合预期） | —（均为 0，符合预期） | **58.91%** |

- 预读全部由 `remote_reduce` 角色核发起（cores 表中 owner/relay/prefetch 三项仅该角色非零）；compressor/index/scatter 均为 0。BS1、BS32 两类预读与 ready 严格为 0，短序列未触发额外读取。
- 没有更多快照/前缀重试/过早读取：`early_rows` 三档全 0，`remote_helper_late` / `late_helper_rows` 全 0，全部 480 rank-iter `route_exchanges=0`，BS32 rank 5 `return_qps=active_qps=31`（无跨机输出）与路由一致。

### 3.3 Combine BS512 轮询等待、对齐与消费（协议核验 2，tail-5 每核均值）

| 指标 (µs) | R37 协议给定 | R38 实测 |
|---|---:|---:|
| `gather_member_poll_max_us`（tail 最大） | — | **63.77** |
| `stage_fence_ticks_us`（remote_reduce 每核） | 写回等待 23.38 | **22.10**（−1.28） |
| `encode_ticks_us`（remote_reduce 每核） | 编码等待 10.59 | **10.40**（−0.19） |
| `member_poll_ticks_us`（remote_reduce 每核） | 成员探测累计 64.22 | **49.98**（−14.24） |
| `gather_half_tail_us` | — | **231.82** |
| `prepare_us`（逐批） | 4.259 | **4.113** |
| `issue_us`（逐批） | 1.724 | **1.776** |
| `half_wait_ticks_us` / `final_poll_ticks_us` / `route_wait_ticks_us`（remote_reduce） | — | 1.27 / 3.21 / 0.29 |
| `reuse_ticks_us`（remote_reduce） | — | 0.00 |

- 预读发起移入前一操作区间后，消费方暴露的 `member_poll_ticks_us` 与 `gather_member_poll_max_us` 均下降（64.22→49.98、tail max 76.09→63.77），`stage_fence_ticks_us` 22.10 与 R37 写回等待 23.38 基本对齐并略降；`prepare_us` / `issue_us` 变化在 ±0.06 µs 内，未发生计时位置迁移带来的虚假收益。整算子 clean 275.33 µs 同步下降，收益真实。
- 其他角色 BS512 每核均值：compressor（14 核）`member_poll_ticks_us` 26.52、`encode_ticks_us` 45.88、`helper_wait_ticks_us` 9.40、`udma_issue_ticks_us` 10.58；index（2 核）`member_poll_ticks_us` 88.31、`encode_ticks_us` 5.32；scatter（8 核）`final_poll_ticks_us` 14.34、`encode_ticks_us` 11.86、`helper_wait_ticks_us` 16.80、`udma_issue_ticks_us` 22.82。

### 3.4 Combine BS512 压缩读取、辅助核与跨机字节（协议核验 3）

| 项 | R37 | R38 |
|---|---:|---:|
| `packed_members` / `raw_members` | 3193.91 / 393.66 | 3193.91 / 393.66 |
| `ordered_dense_reads` | 2747.47 | **2747.47** |
| `framed_reads` | 446.44 | **446.44** |
| `prefix_reads` / `prefix_consumed` | 49.15 | **45.65 / 45.65**（−3.50） |
| `member_helper_packed_rows` / `late_helper_rows` | 2747.47 / 0.00 | 2747.47 / 0.00 |
| `remote_helper_candidates/packed/late` | 1570.59 / 1570.59 / 0.00 | 1570.59 / 1570.59 / 0.00 |
| `last_member_helper_us` | 110.02 | **110.13**（+0.11） |
| `remote_last_submit_us` | 156.22 | **156.58**（+0.36） |
| `half_packed` / `half_raw` / `half_single` | — | 684.06 / 0.00 / 268.53 |
| `half_payload_bytes` / `half_multimember_bytes` | — | 5,979,200 / 4,202,880 |
| `packed_returns` / `raw_returns` | 509.44 / 1.75 | 509.44 / 1.75 |
| `return_runs_1/2/3` | 156.90 / 177.14 / 0.00 | **191.39 / 159.90 / 0.00** |
| `owner_rows` / 加权行数 | 511.19 | 511.19 = 191.39×1 + 159.90×2 ✅ |
| `return_payload_bytes` | 3,144,320 | 3,144,320 |
| `return_bytes`（tail） | — | 3,144,320 |
| `cross_host_rdma_bytes` | 3,155,009.40 | **3,155,561.20** = 3,144,320 + 32×351.2875（480/480 卡次精确相等） |
| `dense_payload_bytes` / `dense_map_bytes` | 19,623,360 / 59,120 | 19,623,360 / 59,120 |
| `udma_bytes` / `udma_batches`（跨机成员路径） | — | 24,071,979 / 588.14 |

- 直接读取路径与 R37 相同（`ordered_dense_reads` 2747.47，逐帧 446.44，合计 3193.91，占压缩成员行 86.0%），提前消费 `prefix_reads` 由 49.15 略降至 45.65 且等于 `prefix_consumed`；跨机辅助候选 1570.59 全命中、无晚到回退。跨机字节严格满足“小计 payload + 每批 32 B 通知”，无额外开销。
- 1/2 行批次分布从 R37 的 156.90/177.14 变为 191.39/159.90（2 行批减少 17.24），总笔数由 334.04 升至 351.29，与预读/流水线重排一致；`remote_last_submit_us` 156.58 未提前（+0.36），辅助核结束 110.13 同样持平，因此 BS512 combine 的 −3.52 µs 收益来自轮询/取数段（§3.3）而非 helper 提前。
- BS512 半区/散点尾部：`scatter_active_sqs` / `scatter_drains` 7 / 7，`scatter_last_so_us` 171.32，`scatter_first_final_us` 141.47，`scatter_tokens_before_quiet` 212.48，`scatter_quiet_max_us` 12.62，`scatter_last_quiet_us` 279.83；`half_active_sqs` / `half_drains` 16 / 16，`half_last_so_us` 245.24，`half_first_final_us` 221.63，`half_tokens_before_quiet` 94.88，`half_quiet_max_us` 7.22，`half_last_quiet_us` 276.53。480 个 rank-iter 全部满足活跃 SQ 数 = 回收数（1 次），逐核 `udma_quiets ≤ 1`；BS1/BS32 scatter/half 活跃 SQ 与回收均为 0（短序列不走该队列）。

### 3.5 Combine RoCE posts / supply（协议核验 4）

| 指标 (BS512) | R37 | R38 |
|---|---:|---:|
| `roce_posts` 总行数（全 BS）/ `clipped` | 58,722 / 0 | **61,481 / 0**（BS1 160、BS32 5,115、BS512 56,206） |
| 每卡每轮批数 `runs` | 334.04 | **351.29** |
| 每批 `payload_bytes` | 6,146 → 8,951（按 BS） | BS1 6,144；BS32 6,146.0；BS512 8,950.85 |
| `prepare_us` / `codec_stall_us` / `issue_us`（逐批） | 4.259 / 0.768 / 1.724 | **4.113 / 0.691 / 1.776** |
| `first_post` / `all_active_started` | 44.45 / 79.26 | **46.15 / 78.66** |
| `first_qp_span` / `last_qp_span` | 34.81 / 22.20 | **32.50 / 20.08** |
| payload 25% / 50% / 75% 提交 | 104.80 / 166.74 / 214.14 | **102.66 / 165.59 / 212.09** |
| `last_post` | 249.57 | **245.40**（−4.17） |
| `payload_bytes` / `rows` | 3,144,320 / 511.19 | 3,144,320 / 511.19 |
| `max_card_post_gap_us`（合并各 QP） | 5.69 | **5.62** |
| `prep_core_us` / `codec_stall_core_us` / `issue_core_us` | 1,422.84 / 256.59 / 575.74 | **1,444.66 / 242.63 / 623.81** |
| `model_service_us` / `model_idle_us` / `model_max_idle_us` | 125.77 / 81.08 / 5.05 | **125.77 / 75.87 / 5.13** |
| `idle_overlap_next_prep_us` / `next_issue_us` | 9.13 / 70.93 | **7.60 / 67.27** |

- 首批提交从 44.45 推迟到 46.15（+1.70，与 half/scatter 重排相关），但全部活跃 QP 首发 78.66（−0.60）、75% 载荷提交 212.09（−2.05）、最后提交 245.40（−4.17）明显提前；供数尾部改善，合并后最大空档 5.62 µs（−0.07），模型断供总时长 75.87 µs（−5.21），单次最大断供 5.13 µs 基本不变。`codec_stall_core_us` 242.63（−13.96），`issue_core_us` 623.81（+48.07）反映预读/下发时序重排，未转化为断供放大。
- BS1/BS32：`roce_posts` 960 / 5,115 行 `clipped=0`；BS32 `runs` 31.97、`prepare_us` 2.324、`codec_stall_us` 0.286、`issue_us` 3.107；`model_idle_us` 4.06。

### 3.6 Combine 尾部观测与最后核（协议核验 4/5）

| 指标 (µs，tail-5 均值) | BS1 | BS32 | BS512 | R37 BS512 |
|---|---:|---:|---:|---:|
| `first_return_us` | 25.874 | 24.121 | 46.621 | 45.44 |
| `last_return_us` | 25.891 | 35.000 | 245.703 | 249.86 |
| `local_first_submit_us` | — | — | 54.392 | 54.16 |
| `remote_last_submit_us` | — | — | 156.575 | 156.22 |
| `last_observed_us` | 38.921 | 52.683 | **266.472** | 269.49 |
| `final_last_us` | 40.228 | 53.391 | **271.780** | 274.55 |
| `output_done_us` | 40.356 | 53.478 | **272.086** | 274.86 |
| `last_quiet_us` | 47.916 | 59.658 | **276.328** | 279.74 |
| `last_core_quiet_us` | 47.916 | 59.657 | **279.944** | 283.76 |
| tail `end_us` | 48.221 | 59.983 | **280.776** | 283.80 |
| `first_final_worker_us` | 3.819 | 27.590 | 90.274 | 90.51 |
| 最后核角色分布（160 卡次） | remote_reduce 160 | remote_reduce 160 | scatter 117 / compressor 21 / remote_reduce 20 / index 2 | scatter 108 / remote_reduce 33 / compressor 17 / index 2 |

- BS512 末次接收观测 266.47（−3.02）、输出 272.09（−2.77）、最后 RoCE Quiet 276.33（−3.41）、最后核 Quiet 279.94（−3.82），全链尾部一致提前约 3 µs，与 clean −3.52 µs 吻合；`last_core_quiet` 略晚于 `last_quiet` 约 3.6 µs，最终规约收尾仍是最紧尾部。
- BS1 combine 固定 core 0 收尾（remote_reduce）；BS32 末核分布 29 个 core、全部 remote_reduce；BS512 末核分布 30 个 core。

### 3.7 最差卡次与后五轮分布（协议核验 6，打点 `end_us`）

| BS / Op | tail5 最差卡次 | end_us | 分布 p25 / median / p75 / max | 卡均 min(rank) / max(rank) |
|---|---|---:|---|---|
| 1 / dispatch | rank 26 iter 9 | 38.851 | 35.380 / 36.134 / 36.841 / 38.851 | 35.179 (14) / 37.310 (26) |
| 1 / combine | rank 2 iter 6 | 53.256 | 46.661 / 47.804 / 50.070 / 53.256 | 44.349 (6) / 52.419 (2) |
| 32 / dispatch | rank 16 iter 9 | 47.471 | 43.867 / 44.642 / 45.216 / 47.471 | 43.333 (8) / 46.227 (16) |
| 32 / combine | rank 30 iter 9 | 65.349 | 58.240 / 59.597 / 61.782 / 65.349 | 56.629 (5) / 63.688 (29) |
| 512 / dispatch | rank 17 iter 8 | 191.723 | 181.205 / 182.682 / 184.854 / 191.723 | 177.976 (8) / 187.070 (17) |
| 512 / combine | rank 1 iter 5 | 291.350 | 277.769 / 280.689 / 283.901 / 291.350 | 274.364 (26) / 287.777 (9) |

- 说明：tail `end_us` 为打点时间线结束，与 clean kernel 均值口径不同，仅用于最差卡次/分布定位；验收以 `r38_summary.csv` clean 全卡均值为准。末次接收观测 max 均值 282.33、输出 max 282.72，与 tail max 同量级。
- 有效带宽粗估（BS512 combine，时钟 384/384 已对齐且 return_bytes 与跨机字节校验一致）：每卡 3,144,320 B 自首笔提交 46.15 至配对卡末次接收观测 266.47 → **14.27 GB/s/卡**（按末次提交 245.40 计 15.78 GB/s/卡），32 卡聚合约 456.7 GB/s；该值仅为发送首笔到配对接收观测的估算，不含报文开销与竞争，不作为断流单独证据。
- 可见的尾部卡倾向：BS1 combine rank 2（52.42 µs）明显慢于卡均最小 44.35；BS512 combine rank 9/1/30 偏高约 +8~12 µs，BS512 dispatch rank 17/16 偏高约 +4~9 µs。

## 4. 结论与待优化点

- 本轮 6 项验收仅 BS512 dispatch 通过（172.4699 µs，目标 <203.713）；其余五项失败，整体 FAIL（1/6）。
- Dispatch 合并计数改动验证有效：`count_to_tasks_max_us` 降低 1.23–1.59 µs、`tasks_built_us` 提前 2.05–2.89 µs，BS1/BS32/BS512 dispatch clean 分别 −3.52 / −1.19 / −1.51 µs；重复扫描代价（`ready_to_scan_max_us` +1.16~1.68 µs）被同步收益覆盖。BS1/BS32 dispatch 仍距目标 4.99 / 7.60 µs。
- Combine 预读与流水线在 BS512 带来 −3.52 µs：轮询等待（49.98 vs 64.22）、`gather_member_poll_max_us`（63.77 vs 76.09）、`codec_stall_core_us`（242.63 vs 256.59）、供数尾部（last_post 245.40 vs 249.57、model_idle 75.87 vs 81.08）与全链尾部（last_observed 266.47 vs 269.49）一致改善；预读命中率 58.91%，BS1/BS32 预读严格为 0。但跨机末次提交（156.58）与辅助核结束（110.13）未提前，BS512 combine 距目标仍差 50.43 µs；BS1/BS32 combine 反而小幅回退（+0.46 / +0.83 µs），短中序列 combine 规约延迟（48.58 / 60.17 vs 目标 30.32 / 39.34）仍是最大缺口。

## 5. 环境、命令与核验

- 源码：两机各自 clean worktree `/data00/zyq/ep32-r38-src` @ `9c71ca8cddedb7a656edc9bf30c50699c78d50d0`，`git status --porcelain --untracked-files=no` 为空；submodules 复用 R37（gitlink 与 R37 相同）：SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809` (release/v1.8.0)、`deep_jit`、`fmt`；`third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 构建（两机分别执行）：`rm -rf third-party/shmem/{build,install}; $PYTHON scripts/build_shmem.py --rebuild` → `SHMEM_RC=0`，`$PYTHON -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir /data00/zyq/r38-wheels-node{0,1}` → `WHEEL_RC=0`；构建脚本 `/data00/zyq/r38_build_node.sh`。
- 哈希：`libshmem.so` 两机构建产物 `f321c198bd2edb213f1f31db5a216dfb73d8575b2cfd63f29f62a6057e7d26c6`，32/32 `loaded_rank_*.json` 实际映射哈希与该值一致；wheel node0 `54e688f2db42ec14a2962e14b0eb40d849c5c2f12dba340855e9223891dc06af`、node1 `037f0174ccd80c9130bf96bacaf764aaf735417d143db5c7e64ab16f5b712f96`；节点隔离安装根 `/data00/zyq/ep32-r38-tmp/ep32-prefix-pipeline-r38-20261230T0736Z/node0/ep32-dc.p1wR9hRG/pkg`、`.../node1/ep32-dc.12vSW7B0/pkg`（32/32 核对通过）。
- 运行（两机间隔 <2 s 启动，各自独立容器）：`bash tests/ubx/run_ep32_r20.sh 1 32 512`（先 `--plan 1 32 512` 通过），环境 `DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_NPU_ARCH=Ascend950`，`DEEPEP_SHMEM_ENDPOINT=tcp://<node0>:33832`，`SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`，`SHMEM_ROOT=/data00/zyq/ep32-r38-src/third-party/shmem/install/shmem`，独立 JIT（清空 `EP_JIT_CACHE_DIR/DJ_JIT_CACHE_DIR/DEEPEP_JIT_CACHE_DIR`），端口 33831/33832，共享 venv 未覆盖安装；运行脚本 `/data00/zyq/r38_run_node.sh`。
- 激活回填字节（每卡/全 32 卡合计，clean 与 stages 相同）：BS1 dispatch 8,192 / 262,144 B、combine 65,536 / 2,097,152 B；BS32 dispatch 262,144 / 8,388,608 B、combine 2,097,152 / 67,108,864 B；BS512 dispatch 4,194,304 / 134,217,728 B、combine 33,554,432 / 1,073,741,824 B（逐卡见 `evidence_ranks.tar.gz` 内 `cache.json`）。
- 关键日志：`r38_run_node0_v2.log` / `r38_run_node1_v2.log`（未入库，大小 10,606,079 / 10,473,826 B），退出状态 `/data00/zyq/ep32-r38-status/ep32-prefix-pipeline-r38-20261230T0736Z/node{0,1}.exit` 均为 `0`。
- 归档：原始打点与逐卡证据脱敏后入库（不含 token/内网地址/本轮 runner 日志）；汇总与逐核 CSV 已 gzip。`evidence_ranks.tar.gz` 含 32 `loaded_rank_*.json`、96 `progress_rank_*.jsonl`、全量 per-rank cache/clock_alignment/replay/stages JSON（不含大体积 `replay_00/` profiler 原始转储）。
- 表格行数：`dispatch_tail.csv` 480、`combine_tail.csv` 480、`dispatch_cores.csv` 26,880、`combine_cores.csv` 26,880、`roce_posts.csv` 61,481、`roce_supply.csv` 480、`iterations.csv` 120、`r38_summary.csv` 12、`summary.csv` 6、`dc_total.csv` 3；`progress_rank_*.jsonl` 96、`loaded_rank_*.json` 32。

## 6. 9 份 JIT 启动头文件哈希（32 rank 完全一致）

```
csrc/kernels/ep/dispatch.hpp                                     098661e7707326fc9af7806549ff6af7a34e4830d099a6d2853bcc9e39527a6b
csrc/ubx/kernels/combine_entry.h                                 9fa055378fbece6d1b094e1a9199735e49399d84a018342d7d68f5d845b40964
csrc/ubx/kernels/combine_ep32.h                                  32660008cc1014728a7b5aafdc5d85885183b2e338987434db9d55e1f8e84a07
csrc/ubx/kernels/combine_ep32_codec.h                            ed22e2d0ceea595f39d6e4c898f3bf620cf48346fc2cedc66bae1a3b023aba12
csrc/ubx/launch.hpp                                              9a4aebd640d544e7e087273bb04eee33664979eaa8fdcddea473e5baa50c3815
deep_ep/include/deep_ep/comm/device_profile.hpp                  7d10d226c285464d182cb67e18a6f6982c2a9cf9e7c4db0cb55b6446f29f8169
deep_ep/include/deep_ep/impls/ep/dispatch.hpp                    63f2d2d244259816cb5e9399cfc47c4fe5356260643cbd520b002ce01e686314
deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp          b1415ca277bba4891b98da74eafb839f298a0858d2a2aab199e2eea96da36852
deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp         d13989d4e9b1bc4d5cd56511f0d43495f0ac8bb062643725c180977c8db7de1f
```

相对 R37，2 份头文件随本轮改动变化（`impls/ep/dispatch.hpp` 63f2dcd2…、`kernels/combine_ep32.h` 32660008…），其余 7 份哈希不变；两节点启动核对一致。
