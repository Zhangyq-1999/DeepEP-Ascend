# RESULT · EP32 OVERLAP QUIET R36 (`1ca4fae`)

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_QUIET_R36.md`
- Branch / commit: `agent1/ep32-overlap-quiet-r36` @ `1ca4fae2b4b83a489d1dc040e8f1a7c921525048`
- Run ID: `ep32-overlap-quiet-r36-20261230T0555Z` (2026-12-30 05:47:16 → 05:57:08 CST, 592 s)
- Setup: 2×16 Ascend 950 EP32, RDMA/UDMA, fresh worktree `/data00/zyq/ep32-r36-src` (`DIRTY=0`), fresh JIT, fresh `MASTER_PORT=33931` / shmem endpoint `:33932`, run-isolated wheel install via `EP32_WHEEL`, per-node `libspot_cache_flush.so` cold+activated-refill; SHMEM `b41a8fa5` (patch `shmem-ep16-udma.patch` sha256 `2ceea051…aefa289`) and wheel rebuilt on both nodes (`SHMEM_RC=0`, `WHEEL_RC=0`).
- Artifacts: `tests/ubx/results/ep32-overlap-quiet-r36/1ca4fae2b4b83a489d1dc040e8f1a7c921525048/udma/ep32-overlap-quiet-r36-20261230T0555Z/`, containing 9 case result JSONs, `cases.json`, `summary.json/csv`, `r36_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `environment.json`, `analysis_r36.txt`, `evidence_ranks.tar.gz` (1472 members: 32 `loaded_rank_*.json` + 96 progress JSONL + 1344 per-rank cache/clock/replay/stages JSONs).

## 1. 验收结论

BS order 1/32/512, exactly `tests/ubx/run_ep32_r20.sh 1 32 512`, H=4096 E=640 topK=8 bf16 shared smooth, capacity 512, clean + stages, all 32 ranks.

| BS | Op | clean mean (µs) | stages mean (µs) | target (µs) | Δ vs target | fastest / slowest (spread) | Verdict |
|---|---:|---:|---:|---:|---:|---|---|
| 1 | dispatch | 40.0555 | 42.1111 | 31.462 | +8.5935 | 38.8074 / 41.1484 (2.3410) | FAIL |
| 1 | combine | 48.1527 | 56.2158 | 30.324 | +17.8287 | 44.2906 / 51.2398 (6.9492) | FAIL |
| 32 | dispatch | 45.7890 | 48.7485 | 36.417 | +9.3720 | 44.0572 / 47.5454 (3.4882) | FAIL |
| 32 | combine | 59.6914 | 66.8988 | 39.341 | +20.3504 | 57.2386 / 63.4790 (6.2404) | FAIL |
| 512 | dispatch | 172.8275 | 183.6256 | 203.713 | −30.8855 | 169.5340 / 176.8754 (7.3414) | **PASS** |
| 512 | combine | 279.3318 | 290.8260 | 224.899 | +54.4328 | 271.5360 / 287.1274 (15.5914) | FAIL |

- **D+C 判定**：仅 BS512 dispatch 单项达标，BS1/32 两项均未达标、BS512 combine 未达标，无两项同时通过的 BS 档，故 **本轮整体 FAIL（1/6 项通过）**。`dc_total.csv` 仅作信息参考：BS1 88.2082、BS32 105.4804、BS512 452.1593 µs。
- 正确性：BS1/32/512 dispatch 与 combine 全部 **passed**，combine 输入均为真实 dispatch 输出（`combine_input=dispatch`），`operator_status` 六项均 passed；每项 `waits_verified=10`，10 次测量（iterations 5–9 计入 clean 统计）。
- 时钟/回放：主表与 stages 各 192 份 `clock_alignment.json` 共 **384/384 accepted**（`records_complete=true`, `all_cores_waited=true`, `no_early_release=true`, `replays_verified=1`, `outputs_checked=10`）。
- JIT/哈希：32 rank 的 9 份 JIT 启动头文件散列完全一致（见 §6）；`libshmem.so` 两机同为 `731cc92d…581a5`，运行加载路径均在各自 run-isolated tmp 下（32/32 `loaded_rank_*.json` 核对通过）；wheel sha256 node0 `37e63cbb…ce714`、node1 `e53ad398…22c4f`。
- 两端 runner 退出码：node0 = 0，node1 = 0。

## 2. 与 R35 clean 均值逐项对比（协议给定 R35 值）

| BS | Op | R35 (µs) | R36 (µs) | Δ (µs) |
|---|---:|---:|---:|---:|
| 1 | dispatch | 40.1106 | 40.0555 | −0.0552 |
| 1 | combine | 51.3026 | 48.1527 | −3.1499 |
| 32 | dispatch | 46.0421 | 45.7890 | −0.2531 |
| 32 | combine | 59.3062 | 59.6914 | +0.3852 |
| 512 | dispatch | 172.8553 | 172.8275 | −0.0278 |
| 512 | combine | 280.3566 | 279.3318 | −1.0248 |

BS512 dispatch 相对 R32 成绩 171.073 µs 仍高 1.75 µs，与 R34/R35 同处 ~173 µs 水平。R36 主要收益在 BS1 combine（−3.15 µs）与 BS512 combine（−1.02 µs），BS32 combine 基本持平（+0.39 µs）。

## 3. 供数定位与判读

### 3.1 Dispatch：前缀直接读取与建表（tail-5 均值）

| BS | route_first_post | paired_seen | paired_route_seen | count_forward | **count_end** (R35) | prefix_join_end | prefix_ready | prefix_loaded | **tasks_built** (R35) | max_task_build | end |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.715 | 25.933 | 20.236 | 24.813 | **29.261** (29.526) | 31.566 | 33.658 | 34.653 | **35.366** (35.388) | 0.970 | 39.205 |
| 32 | 4.891 | 30.782 | 20.601 | 24.938 | **29.341** (29.476) | 31.679 | 33.891 | 34.842 | **35.750** (35.740) | 1.235 | 45.699 |
| 512 | 10.548 | 37.112 | 30.574 | 37.100 | **42.063** (41.386) | 44.602 | 46.939 | 47.944 | **49.239** (48.265) | 1.710 | 180.613 |

- BS1/BS32 Count 到齐与建表与 R35 基本一致（Δ ≤ +0.24 µs）；BS512 Count 收齐 42.06（+0.68 µs）、建表完成 49.24（+0.98 µs），性能与 R35 持平（172.83 vs 172.86）。前缀发布/读回落在 44.60–47.94 µs，未改变关键路径；`max_task_build_us` 三档 0.97 / 1.24 / 1.71 µs，无建表尾刺。
- 其他字段：`quantized_rows` 1/32/512；`active_qps` 1/8/8；`local_route_bytes` 704 / 6656 / 0 B；`fold_issue_max_us` 1.106 / 1.039 / 1.038；`prepack_end_us` 6.77 / 7.07 / 16.99；`stripe_ready_us` 7.54 / 7.82 / 13.03；`receive_count_end_us` 29.26 / 29.34 / 42.06。
- BS512 仍为三段传输：`rdma_phase0/1/2_post_us` = 14.592 / 17.393 / 19.335（first = 13.507 / 16.930 / 18.639），`paired_last_arrive_us` 138.056、`mirror_last_arrive_us` 150.015、`mirror_end_us` 176.229；`paired_udma_requests/batches` 1021.7 / 620.2，`mirror` 903.5 / 495.6。
- `fold_issue_max_us` 仅反映计划生成指令发射与背压，三档 ≤1.11 µs；未见阻塞。Dispatch 精度与 fold 复用相关检查全部 passed（含首个 fold、连续回放和真实 Combine）。

### 3.2 Combine BS512 压缩、半区与跨机小计（tail-5，每 rank-iter 均值）

| 项 | R35 | R36 | 说明 |
|---|---:|---:|---|
| 成员总行 `member_rows` | 4096.00 | 4096.00 | 不变 |
| 成员压缩/原值行 `packed_members`/`raw_members` | 3193.91 / 393.66 | 3193.91 / 393.66 | 压缩率 89.0% / 原值 11.0% |
| 成员压缩 payload/map 字节 | — | 19,623,360 / 59,120 | `dense_payload_bytes` / `dense_map_bytes` |
| 跨半区压缩/原值行 `half_packed`/`half_raw` | 684.06 / 0.00 | 684.06 / 0.00 | `half_single` 268.53，`half_merged_runs` 121.38→119.64 |
| 跨半区小计字节 `half_payload_bytes` | 5,979,200 | 5,979,200 | `half_multimember_bytes` 4,202,880，`shared_index_bytes` 16,960 |
| 跨机压缩/原值行 `packed_returns`/`raw_returns` | 509.44 / 1.75 | 509.44 / 1.75 | 与 R35 相同 |
| 合并批次数 `merged_returns` | 181.04 | 178.01 | 1 行批 149.10→155.16，2 行批 181.04→178.01 |
| 跨机 1/2/3 行批次 `return_runs_1/2/3` | 149.10 / 181.04 / 0.00 | 155.16 / 178.01 / 0.00 | `nonadjacent` 0；加权 1×155.16+2×178.01=511.19=`owner_rows` 511.188=`packed+raw` ✅ |
| 跨机小计 payload 字节 `return_payload_bytes` | 3,144,320 | 3,144,320 | 不变 |
| RoCE 实际字节 `cross_host_rdma_bytes` | 3,154,884.60 | 3,154,981.60 | 3,144,320+32×333.175=3,154,981.6 精确相等；较 R35 +97 B（runs 330.14→333.18，多 3.03 次 32 B 通知） |
| `helper_rows` / `late_helper_rows` | 2747.47 / 0.00 | 2747.47 / 0.00 | `member_helper_packed_rows` 2747.47，`member_helper_late_rows` 0 |
| `remote_helper_candidates/packed/late` | 1570.59 / 1570.59 / 0.00 | 1570.59 / 1570.59 / 0.00 | 候选全部采用，无晚到回退 |
| `member_helper` 晚到行 | 0.00 | 0.00 | BS1/BS32 无 helper（全 0） |

BS1/BS32 未启用 helper：`member_helper_packed_rows`/`remote_helper_candidates` 均为 0；BS1/BS32 的跨机小计 payload 分别为 6,144 B/rank-iter（1 行）与 196,480 B/rank-iter（约 32 行）。

### 3.3 Combine 短序列 BS1 与 BS32 对照

- **BS1 短序列**（160 rank-iter 逐核核对）：role 3（other remote half）`half_sent0_us` 共 315 个核次非零，均值 15.043 µs（10.83–21.07）；role 2（paired RoCE endpoint）`half_seen0_us` 共 155 个核次非零，均值 18.156 µs（14.29–23.77）。其中 rank 6 的 5 个 rank-iter 无 `half_seen0_us` 标记（该 rank 仅 core0 记录首个跨机提交 20.58–22.08 µs 与 RoCE Quiet 42.63–44.29 µs）；rank 14 的 5 个 rank-iter 仅 1 个 `half_sent0_us` 核次（15.91–16.48 µs）。逐核示例（rank 0 iter 5）：local core40 `half_sent0_us=13.243`，remote core0 `half_seen0_us=14.387`、首跨机提交 `partial_send_first_us=21.898`、RoCE Quiet `quiet_begin_us=22.443` → `quiet_end_us=44.097`。
- BS1 tail：`last_core_quiet_us` 48.101、`output_done_us` 40.513、`last_observed_us` 38.949、`final_last_us` 40.128，最后核固定 core 0（remote_reduce）。
- **BS32 对照**：rank 5 全部 5 轮 `active_qps=return_qps=31`，且逐核 core 17 无 `partial_send`/无回传提交；rank 21 core 17 有提交。与“源 rank 21 token 17 只命中本机、rank 5 QP17 无回传符合路由”一致，其余 31 个 rank 全部 `return_qps=32`。BS32 `route_exchanges=0`。
- BS1/BS32 `route_exchanges=0`，无 helper、无 early rows。

### 3.4 Combine BS512：提前领取最终规约与 Quiet 重叠

| 指标 | R36 BS512 |
|---|---:|
| `active_qps` / `return_qps` | 32 / 32 |
| `first_return_us` / `last_return_us` | 44.98 / 248.49 |
| `last_observed_us` / `last_quiet_us` | 268.25 / 278.64 |
| `final_last_us` / `output_done_us` | 273.91 / 274.26 |
| `first_final_worker_us` / `last_member_helper_us` | 89.07 / 115.88 |
| `remote_last_submit_us` / `local_first_submit_us` | 155.66 / 53.95 |
| `scatter_active_sqs` / `scatter_drains` | 7 / 7 |
| `scatter_last_so_us` / `scatter_first_final_us` | 170.05 / 140.12 |
| `scatter_tokens_before_quiet` / `scatter_quiet_max_us` | 212.30 / 12.70 |
| `half_active_sqs` / `half_drains` | 16 / 16 |
| `half_last_so_us` / `half_first_final_us` | 241.88 / 219.40 |
| `half_tokens_before_quiet` / `half_quiet_max_us` | 109.78 / 6.87 |
| `last_core_quiet_us` / tail `end_us` | 282.84 / 282.99 |

- 逐核不变量：全部 480 个 rank-iter（3 BS × 32 rank × 5 iter）`scatter_active_sqs == scatter_drains` 且 `half_active_sqs == half_drains`；BS512 每个 rank-iter 固定 7 + 16 条活跃 SQ、与回收次数相等；逐核 `udma_quiets ≤ 1`（无重复回收）。BS1/BS32 的 `scatter_*/half_*` 活跃 SQ 与回收均为 0（短序列不走这两组队列）。
- 与 R35 相比，BS512 的 `tokens_before_quiet` 从 0/0 变为 212.30/109.78，证明最终规约在 Quiet 结束前即已实际完成 token；`output_done` 提前到 274.26 µs（R35 279.99，−5.74 µs），`last_observed` 268.25（R35 271.31，−3.07 µs），`last_quiet` 278.64（R35 283.05，−4.42 µs），tail `end` 282.99（R35 283.52，−0.53 µs）。
- R36 的 `remote_helper_candidates=1570.59` 全部 packed、`late=0`，`last_member_helper=115.88`（R35 116.28），`remote_last_submit=155.66`（R35 155.32），`last_return=248.49`（R35 248.29）：跨机返回主链与 R35 基本一致，因此 BS512 combine clean 仅改善 1.02 µs。

### 3.5 BS512 RoCE posts / supply（tail-5 均值，R36 vs R35）

| 指标 | R35 | R36 |
|---|---:|---:|
| `roce_posts` 行数（全卡全轮） | — | 58,583（`clipped=0`） |
| 每 QP `prepare_us` / `codec_stall_us` / `issue_us`（BS512） | — | 4.369 / 0.682 / 1.766 |
| `first_post` / `all_active_started` | 44.70 / 82.22 | 44.49 / 82.30 |
| `first_qp_span` / `last_qp_span` | 37.52 / 21.52 | 37.81 / 22.20 |
| payload 25/50/75% post | 107.97 / 166.15 / 212.33 | 107.45 / 165.66 / 212.28 |
| `last_post` | 248.03 | 248.24 |
| `runs` / `rows` / `payload_bytes` | 330.14 / 511.19 / 3,144,320 | 333.18 / 511.19 / 3,144,320 |
| `max_card_post_gap_us` | 5.42 | 5.43 |
| `prep_core_us` / `codec_stall_core_us` / `issue_core_us` | 1448.15 / 226.05 / 588.57 | 1455.72 / 227.21 / 588.36 |
| `model_service_us` / `model_idle_us` / `model_max_idle_us` | 125.77 / 79.24 / 4.83 | 125.77 / 79.73 / 4.81 |
| `idle_overlap_next_prep_us` / `next_issue_us` | 7.43 / 71.21 | 7.32 / 71.62 |

分阶段看，多 QP 合并后的供数缺口与 R35 同量级（`max_card_post_gap` 5.43 µs，`model_max_idle` 4.81 µs），接收/输出尾部略提前；BS512 combine 的剩余 54.43 µs 目标差距仍主要在跨机成员→辅助压缩→返回主链（与 R35 一致），Quiet 尾部不再是决定项。

### 3.6 最差卡次与后五轮分布

- BS1：dispatch 最差 rank 16 iter 9 `end_us=44.414`（tail5 卡均 range 38.078–40.607）；combine 最差 rank 13 iter 8 `end_us=53.892`（卡均 range 43.760–52.160）。
- BS32：dispatch 最差 rank 28 iter 5 `end_us=49.449`（卡均 44.818–47.154）；combine 最差 rank 18 iter 7 `end_us=64.493`（卡均 56.790–62.367）。
- BS512：dispatch 最差 rank 10 iter 7 `end_us=187.082`（卡均 177.516–183.714）；combine 最差 rank 9 iter 6 `end_us=292.141`（卡均 276.975–289.929）。
- BS512 combine 最后完成核分布：scatter 112、remote_reduce 31、compressor 17 个 rank-iter，主要核心 36（29 次）、39（18）、35（17）、33（15）、37（12）。

## 4. 结论与待优化点

- 本轮 6 项验收目标仅 BS512 dispatch 通过（172.828 µs，目标 <203.713）；BS1/32 的 dispatch/combine 与 BS512 combine 均未达标，整体 FAIL。
- Dispatch 前缀直接读取未引入回退（三档 −0.03~−0.06 µs），BS512 建表 1.71 µs 无尾刺，三段传输保持；但相对 R32 基线仍有 ~1.75 µs 差距，前缀优化本身不构成新的 dispatch 收益。
- Combine 大批次成功实现 Quiet 与最终规约重叠（BS512 回收前 token 数 0→212/110，`output_done` −5.74 µs、`last_quiet` −4.42 µs），但 clean 仅缩短 1.02 µs；跨机返回主链（末次成员提交 155.66、末次返回 248.49、辅助压缩结束 115.88）与 R35 基本一致，BS512 距目标仍差 54.43 µs。
- BS1 短序列使 BS1 combine 改善 3.15 µs（51.30→48.15），但距目标仍差 17.83 µs；BS32 combine 59.69 距目标 20.35 µs，短/中序列规约延迟仍是主要差距。

## 5. 环境、命令与核验

- 源码：两机各自 clean worktree `/data00/zyq/ep32-r36-src` @ `1ca4fae2b4b83a489d1dc040e8f1a7c921525048`，`git status --porcelain --untracked-files=no` 为空；submodules 复用（与 R35 相同 gitlink）：SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809` (release/v1.8.0)、`deep_jit`、`fmt`；`third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 构建（两机分别执行）：`rm -rf third-party/shmem/{build,install}; $PYTHON scripts/build_shmem.py --rebuild` → `SHMEM_RC=0`，`$PYTHON -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir /data00/zyq/r36-wheels-node{0,1}` → `WHEEL_RC=0`；构建脚本 `/data00/zyq/r36_build_node{0,1}.sh`。
- 哈希：`libshmem.so` 两机 `731cc92df8d8e17f1c2261fa26c337f25fe1d41305cf799e31862bf6601581a5`；wheel node0 `37e63cbbdd58f50cf7d9bee26f7c759607a9b6c773fb43fb515007ca9dcce714`、node1 `e53ad398b633696c23ef508a2c59ff1dad324191889e13af640eeb11f6b22c4f`；节点隔离安装根 `/data00/zyq/ep32-r36-tmp/ep32-overlap-quiet-r36-20261230T0555Z/node0/ep32-dc.2cGRikve/pkg`、`.../node1/ep32-dc.aStr7mPA/pkg`（32/32 `loaded_rank_*.json` 一致；实际映射 `libshmem.so` sha256 与构建哈希相同）。
- 运行（两机间隔 <1 s 启动，各自独立容器）：`bash tests/ubx/run_ep32_r20.sh 1 32 512`（先 `--plan 1 32 512` 通过），环境 `DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_NPU_ARCH=Ascend950`，`SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`，`SHMEM_ROOT=/data00/zyq/ep32-r36-src/third-party/shmem/install/shmem`，独立 JIT（清空 `EP_JIT_CACHE_DIR/DJ_JIT_CACHE_DIR/DEEPEP_JIT_CACHE_DIR`），端口 33931/33932。
- 激活回填字节（每卡/全 32 卡合计）：BS1 dispatch 8,192 / 262,144 B、combine 65,536 / 2,097,152 B；BS32 dispatch 262,144 / 8,388,608 B、combine 2,097,152 / 67,108,864 B；BS512 dispatch 4,194,304 / 134,217,728 B、combine 33,554,432 / 1,073,741,824 B（clean 与 stages 相同，逐卡见 `evidence_ranks.tar.gz` 内 `cache.json`）。
- 关键日志：`r36_run_node0.log` / `r36_run_node1.log`（未入库，大小 10,606,079 / 10,473,820 B），退出状态 `/data00/zyq/ep32-r36-status/ep32-overlap-quiet-r36-20261230T0555Z/node{0,1}.exit` 均为 `0`；runner 脚本 `/data00/zyq/r36_run_node.sh`。
- 归档：原始打点与逐卡证据脱敏后入库（不含 token/内网地址/本轮 runner 日志）；汇总与逐核 CSV 已 gzip。`evidence_ranks.tar.gz` 1472 成员含 32 `loaded_rank_*.json`、96 `progress_rank_*.jsonl`、1344 份 per-rank cache/clock_alignment/replay/stages JSON。

## 6. 9 份 JIT 启动头文件哈希（32 rank 完全一致）

```
csrc/kernels/ep/dispatch.hpp                                     098661e7707326fc9af7806549ff6af7a34e4830d099a6d2853bcc9e39527a6b
csrc/ubx/kernels/combine_entry.h                                 9fa055378fbece6d1b094e1a9199735e49399d84a018342d7d68f5d845b40964
csrc/ubx/kernels/combine_ep32.h                                  3eae47e67f9ced353ea1ce1981cb61d960f5fb646227d7f7e8cff204a864c553
csrc/ubx/kernels/combine_ep32_codec.h                            ed22e2d0ceea595f39d6e4c898f3bf620cf48346fc2cedc66bae1a3b023aba12
csrc/ubx/launch.hpp                                              9a4aebd640d544e7e087273bb04eee33664979eaa8fdcddea473e5baa50c3815
deep_ep/include/deep_ep/comm/device_profile.hpp                  7d10d226c285464d182cb67e18a6f6982c2a9cf9e7c4db0cb55b6446f29f8169
deep_ep/include/deep_ep/impls/ep/dispatch.hpp                    f195bfd8f1b5a7707efbd9c3ad7f63a59f6c670926ec3e614323055325f4f3fc
deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp          b1415ca277bba4891b98da74eafb839f298a0858d2a2aab199e2eea96da36852
deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp         3c82dd6bec8165e6586bd022893a1f5f03e93252da661e33ed2cb290d7f31bf9
```

相对 R35，3 份头文件随本轮改动变化（`impls/ep/dispatch.hpp`、`layout/ep/ep32_roce_protocol.hpp`、`kernels/combine_ep32.h`），其余 6 份哈希不变；两节点启动核对一致。
