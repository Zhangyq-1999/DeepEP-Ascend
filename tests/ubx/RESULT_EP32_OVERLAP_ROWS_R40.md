# EP32 overlap-rows R40 测试结果（`agent1/ep32-overlap-rows-r40`）

- 协议：`tests/ubx/PROTOCOL_EP32_OVERLAP_ROWS_R40.md`
- 被测提交：`c07c883aaa61b4d5931eb9616807aaf91025885d`（`perf(ep32): overlap count cleanup and pair host operands before RoCE returns`）
- 测试轮次：`ep32-overlap-rows-r40-20261230T0922Z`，benchmark run id `12300122_i9bixvig`
- 环境：ubx1+ubx2（2×16 Ascend 950，32 rank），CANN `9.2.T101`，Python 3.11 `/data00/zyq/ep32-round5-venv`，`DEEPEP_EP32_UDMA=1`、`DEEPEP_LL_BACKEND=rdma`、`DEEPEP_NPU_ARCH=Ascend950`、`DEEPEP_LL_REFERENCE_PROFILE=OFF`、`SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`
- 轮次时间：2026-12-30 09:21:45 CST 启动，09:32:21 CST 结束；两机 runner exit code 均为 `0`
- 隔离：源码 `/data00/zyq/ep32-r40-src`（两机独立），新 `MASTER_PORT=33881` / shmem endpoint `33882`，新 JIT/TMP 目录 `/data00/zyq/ep32-r40-tmp/ep32-overlap-rows-r40-20261230T0922Z/node{0,1}`，两机启动间隔 3 s，无外层 torchrun
- 触发说明：启动前两机 NPU 被外部 `python3.11 bench.py` 任务占用至 09:21:41 CST；按“有他人占用只查不杀、等待”规则等待其退出并确认 16/16 卡空闲后自动拉起，未触碰外部进程

## 结论

**3 个 BS 的 Dispatch/Combine 精度与复用检查全部通过；`clock` 384/384 aligned；clean 性能 6 项中仅 BS512 Dispatch 通过（1/6 pass），整体仍不达标。**

| BS | 算子 | clean 均值 (µs) | 最快/最慢 rank (µs) | 卡间 spread (µs) | R39 (µs) | R40−R39 (µs) | 目标上限 (µs) | 实测−目标 (µs) | 判定 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | Dispatch | 37.0113 | 35.8946 / 38.4650 | 2.5704 | 37.2885 | −0.2772 | 31.462 | +5.5493 | FAIL |
| 1 | Combine | 49.7583 | 44.7504 / 53.1218 | 8.3714 | 50.0811 | −0.3228 | 30.324 | +19.4343 | FAIL |
| 32 | Dispatch | 44.1087 | 42.9258 / 45.4834 | 2.5576 | 43.6149 | +0.4938 | 36.417 | +7.6917 | FAIL |
| 32 | Combine | 60.2265 | 57.7220 / 63.4288 | 5.7068 | 60.1598 | +0.0667 | 39.341 | +20.8855 | FAIL |
| 512 | Dispatch | 172.8433 | 169.9524 / 177.8584 | 7.9060 | 173.0544 | −0.2111 | 203.713 | −30.8697 | **PASS** |
| 512 | Combine | 275.9573 | 270.0668 / 282.1254 | 12.0586 | 277.4369 | −1.4796 | 224.899 | +51.0583 | FAIL |

- Dispatch+Combine 同卡参考（`dc_total.csv`）：BS1 `86.7696`（fastest rank sum `82.1546` / slowest `90.3868`），BS32 `104.3352`（`101.3068` / `107.6482`），BS512 `448.8006`（`441.2754` / `454.5516`）；相对 R39 分别为 −0.6000 / +0.5605 / −1.6907 µs。
- stages（冷 cache + 激活回填）均值：Dispatch `38.7361 / 47.0500 / 184.4477`（R39 `39.0824 / 47.2654 / 185.3053`）；Combine `58.7263 / 69.4271 / 290.7786`（R39 `58.5100 / 68.8767 / 290.5932`）。BS1/32 Combine 相对 R37 的 `48.1176 / 59.3497` 仍高 `+1.6407 / +0.8768 µs`。
- 本轮收益很小且不一致：BS1 双算子、BS512 双算子小幅下降（−0.21～−1.48 µs），BS32 Dispatch 反升 +0.49 µs、Combine +0.07 µs；BS512 Dispatch 仍比 R32 最好值 `171.073 µs` 慢约 1.77 µs。清理计数与配对 host operand 前移没有带来指标级突破。

## 一、轮次身份与证据完整性

| 项目 | 值 |
|---|---|
| 两机源码 | `/data00/zyq/ep32-r40-src`（同一 worktree commit，submodule 复用 R39，gitlink 与 R39 一致） |
| submodule 提交 | shmem `b41a8fa5`（release/v1.8.0）、deep_jit `65f5139`、fmt `40626af`、catlass `2b4bd7c` |
| 构建方式 | 两机各独立 `python scripts/build_shmem.py --rebuild` + `pip wheel`；venv 未安装 wheel |
| 实际加载 SHMEM | 32 rank 均为 `/data00/zyq/ep32-r40-tmp/.../ep32-dc.ID/pkg/deep_ep/.../libshmem.so`，sha256 `2dfe967cfdd3ed9647f3b6c83f4333ce11ebb61b030330260c00836bc39b5281`（两机一致，与各自构建产物一致） |
| SHMEM 补丁 | `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`（与 R39 一致） |
| 加载 wheel | node0 sha256 `bccdee10addcf545e475510d533f8b584055590c8d88383cfc91a6d35273263a`；node1 sha256 `eba76feb4f604664439807a71fcc6cc513f3a6bf28b2ae43f343522de559574c`（32 rank 均与各自节点构建包一致） |
| JIT 头文件 | 9 个（32 rank 一致）：`csrc/kernels/ep/dispatch.hpp` `098661e7...`、`csrc/ubx/kernels/combine_entry.h` `9fa05537...`、`csrc/ubx/kernels/combine_ep32.h` `b690c04a...`、`csrc/ubx/kernels/combine_ep32_codec.h` `ed22e2d0...`、`csrc/ubx/launch.hpp` `9a4aebd6...`、`deep_ep/include/deep_ep/comm/device_profile.hpp` `7d10d226...`、`deep_ep/include/deep_ep/impls/ep/dispatch.hpp` `17bbe359...`、`dispatch_ep32_urma.hpp` `b1415ca2...`、`ep32_roce_protocol.hpp` `d13989d4...` |
| 激活策略 | clean 与 stages 同配置：冷 cache + 激活回填，10 轮/rank，仅取 `iteration 5..9` tail5；静态 kernel，ACLGraph，SuperKernel off |
| 正确性 | BS1/32/512 `correctness=passed`、`combine_input=dispatch`，dispatch/combine 均 `passed`，`errors=[]`；无失败项，summary `status=completed`（无需 admission.csv，未生成 dc_total 以外的失败记录） |
| clock | 主时钟 192 份 + stages 192 份共 **384/384 accepted**（`records_complete/all_cores_waited/no_early_release=true`，`replays_verified=1`，`count_outputs_checked=10`）；reanchor 检查 384 项全 accepted，最大 `|residual|=1232 cycles`（均在对应 `limit_cycles` 内），两机日志无 clock warning |
| 退出日志 | node0 `r40_run_node0.log` 10,521,699 B / node1 10,389,677 B；进程清理仅结束后 16 条 `ElasticBuffer.__del__` teardown traceback（与 R39 相同），无其他非 teardown 异常 |

归档同时保留原始 `roce_posts.csv.gz` 的 `clipped=0` 全量逐 QP 提交定位（`60896` 行：BS1 160 / BS32 5115 / BS512 55621），用于核验 prepare/issue/quiet/role 口径；`roce_supply.csv` 每轮卡 160 行、`combine_tail/dispatch_tail` 每档 160 行、`combine_cores/dispatch_cores` 每档 8960 行、`iterations.csv` 120 行。大表已 gzip + 压缩，小表保留原文。

## 二、BS1/BS32 小批量与空闲 owner 行为

- BS1 首笔实际 RoCE 提交（`roce_posts.csv` 逐 rank-轮取最早 `post_us`，再取 tail5 均值）为 **27.8295 µs**（min 21.48 / max 33.47；`roce_supply.first_post_us` 均值同值），相对 R39 `27.39 µs` 为 **+0.44 µs**；Combine `last_quiet_us` 50.4889 µs（R39 50.31，+0.18）。BS1 尾段 `first_return_us=28.1959`、`last_return_us=28.2038`、`output_done_us=43.3539`。
- BS32 首笔提交均值 **24.7609 µs**（min 16.85 / max 31.74），`last_post_us=35.4023`、`last_quiet_us=61.1725`、`output_done_us=55.3369`。
- BS32 rank5 的 QP17 在全部 10 轮中 `cross_host_rdma_bytes / return_payload_bytes / return_runs_1..3 / expert_read_bytes / packed_members / helper_rows / local_rows` 全为 0，role=`remote_reduce`；rank5 活跃/返回 QP 均为 **31/31**（QP17 空转符合预期）。全 480 个 tail5 rank-轮 `active_qps==return_qps`；BS1 1/1、BS32 31.9688、BS512 32/32。BS1 last_core 恒为 core0（远程规约），BS32 last_core 27 个不同核且角色全为 `remote_reduce`。
- 小批量的主要延迟仍落在尾段 `gather_member_poll_max_us`（BS1 1.7548 / BS32 6.6675）与最终返回后半段，BS1/32 Combine 相对目标分别差 +19.43 / +20.89 µs，未出现结构性改善。

## 三、BS512 Combine 细节

### 3.1 成员探测/写回等待/编码等待（对照 R39）

| 指标（remote_reduce 32 核均值） | R39 | R40 | Δ |
|---|---:|---:|---:|
| `member_poll_ticks_us` | 48.28 | 47.3591 | −0.92 |
| `stage_fence_ticks_us`（写回等待） | 20.47 | 24.6911 | +4.22 |
| `encode_ticks_us`（编码等待） | 7.60 | 3.1468 | −4.45 |

- 编码等待下降 4.45 µs，但写回等待（stage fence）上升 4.22 µs，两者基本抵消；`last_member_helper_us` 由 109.73 升至 **111.0224**（+1.29），`remote_last_submit_us` 由 156.20 升至 **156.9299**（+0.73），`gather_half_tail_us` 由 233.24 降到 **231.8121**（−1.43），规约端未变快。
- 预读命中（`owner_prefetches=358.7625` + `relay_prefetches=285.3375`，`prefetch_ready=381.8375`）为 **59.28%**，低于 R39 的 60.22%（−0.94 pp）；`remote_helper_candidates=1570.5938` 与 `remote_helper_packed=1570.5938` 全命中、`late=0`（与 R39 一致，helper 行 `2747.4688`）。

### 3.2 按提交顺序四分波（tail5，`roce_posts.csv`，仅 clipped=0 行）

| 波次 | 提交时间区间均值 `post_us` | payload/次 (B) | rows/次 | `prepare_us` | `codec_stall_us` | `issue_us` |
|---|---:|---:|---:|---:|---:|---:|
| wave0（前 25% 提交） | 72.31 | 7139.99 | 1.1576 | 3.5580 | 0.0809 | 2.1265 |
| wave1（25–50%） | 127.58 | 8964.29 | 1.4586 | 4.1905 | 0.2111 | 1.5981 |
| wave2（50–75%） | 182.03 | 9740.84 | 1.5845 | 4.3760 | 0.2469 | 1.5972 |
| wave3（后 25%） | 227.25 | 10348.13 | 1.6834 | 4.3186 | 0.3806 | 1.5586 |

- 全量 55,621 条 BS512 提交均值 `rows=1.4705`、`payload=9044.99 B`、`prepare_us=4.1100`（R39 4.272）、`codec_stall_us=0.2296`（R39 0.4404）、`issue_us=1.7207`（R39 1.7047）；`clipped=0`。
- 小计末次发出：`subtotal_post0_us=90.0792`、`subtotal_post7_us=245.8054`（`last_post_us=245.515`）；之后 `output_done_us=274.6271`（R39 274.13）、`last_quiet_us=278.1915`（R39 278.31）、`half_last_quiet_us=278.2772`，`scatter_last_quiet_us=282.0902`（R39 282.029，+0.06）。

### 3.3 RoCE 供给与带宽

| 指标 | R39 | R40 | Δ |
|---|---:|---:|---:|
| `first_post_us` | 45.77 | 47.2280 | +1.46 |
| `all_active_started_us` | 80.36 | 80.1961 | −0.16 |
| `first_qp_span_us` / `last_qp_span_us` | 34.58 / 20.77 | 32.9681 / 19.1735 | −1.61 / −1.60 |
| `payload25/50/75_post_us` | 104.02 / 166.76 / 213.22 | 104.2001 / 166.7790 / 213.4339 | +0.18 / +0.02 / +0.21 |
| `last_post_us` | 247.10 | 245.5150 | −1.59 |
| 单 QP 最大提交间隔 `max_post_gap_us` | 60.504 | 59.4482 | −1.06 |
| 单卡最大间隔 | 5.554 | 5.6107 | +0.06 |
| `model_service_us` / `model_idle_us` | 125.77 / 77.65 | 125.7728 / 75.8249 | 0.00 / −1.83 |
| `prep_core_us` / `codec_stall_core_us` / `issue_core_us` | 1482.05 / 152.78 / 591.42 | 1428.7644 / 79.8027 / 598.1672 | −53.29 / −72.98 / +6.75 |
| `idle_overlap_next_prep_us` / `idle_overlap_next_issue_us` | 8.83 / 68.13 | 8.1264 / 66.6566 | −0.70 / −1.47 |

- BS512 全部 160 个 rank-轮 `active_qps=return_qps=32`，`payload_bytes=3144320`、`rows=511.1875`、`runs=347.6313`；`first_post → last_observed(268.19 µs)` 有效吞吐约 **14.23 GB/s/card × 32 = 455.4 GB/s**（`first_post → last_post` 约 15.86 GB/s/card × 32 = 507.4 GB/s）。

## 四、压缩、批次与字节核验

- BS512 Combine 行级压缩：owner `packed_returns=509.4375` + `raw_returns=1.75` = **511.1875 行**；成员行 `packed_members=2747.4688` + `raw_members=393.6562` = 3141.125 行，原始行占 **12.53%**（与 R39 相同）；`helper_rows=2747.4688`、`late_helper_rows=0`、`raw_members` 与 R39 一致的主体不变。
- 返回 1/2/3 行批次：`return_runs_1=184.075`、`return_runs_2=163.5563`、`return_runs_3=0`，总批次 `347.6313/卡/轮`；加权行数 `184.075×1 + 163.5563×2 = 511.1876 ≈ owner_rows 511.1875` 吻合。
- RoCE 字节：`cross_host_rdma_bytes=3155444.2 = return_payload_bytes(3144320) + 32×347.6313(11124.2)`；逐核核验 **160/160 per BS**（BS1 160/160、BS32 160/160、BS512 160/160，共 480/480）精确到 1 B 内；无 clipped 提交。
- Gather 读取：按本轮解析器口径，`ordered_dense_reads=2747.4688`、`framed_reads=446.4375`、`prefix_reads=45.8188`（`prefix_consumed=45.8188`；Gather 专用槽含义较 R39 已变，不与 R39 旧 `62466` 直接比较）；`dense_payload_bytes=19623360`、`dense_map_bytes=59120`、`udma_bytes=24071979`、`udma_batches=587.9813`、`partial_tokens=952.5938`、`final_tokens=512`。

## 五、空闲/恢复行计数核验与最后核角色

| BS | `mixed_owners` 每轮全 32 卡合计 | 期望 | `paired_halves`（iter5..9） | `resumed_owners` | `held_complete` |
|---|---:|---:|---|---|---|
| 1 | 30（5 轮均为 30） | 30 | 0 | 30/30/30/30/30（均值 30） | 30（均值） |
| 32 | 889（5 轮均为 889） | 889 | 140/152/145/136/162（均值 147.0） | 672/676/672/673/661（均值 670.8） | 632/628/622/634/610（均值 625.2） |
| 512 | 14090（5 轮均为 14090） | 14090 | 6777/6746/6755/6800/6791（均值 6773.8） | 2177/2297/2303/2260/2226（均值 2252.6） | 1665/1752/1753/1696/1695（均值 1712.2） |

- 三档 `mixed_owners` 每轮合计分别精确等于 30 / 889 / 14090；`paired_halves` 与 `resumed_owners` 可重叠，`held_complete` 属于恢复行且不计入配对（协议口径）。
- 全 480 个 tail5 rank-轮 `route_exchanges=0`、`active_qps==return_qps`。
- BS512 last_core 角色：scatter 122 / compressor 18 / remote_reduce 18 / index 2（R39 125/8/23/4）；出现在 28 个不同物理核（R39 29）。
- SQ 与 early drain：scatter 活跃 SQ 7 / drains 7，half 活跃 SQ 16 / drains 16，全部 tail5 rank-轮相等；逐核 `udma_quiets` 最大 1，每轮共 23 次 Quiet（=7 scatter + 16 half SQ，各一次）。`scatter_early_drains` 均值 0.0125、最大 1（12 轮触发中 2 轮各 1 次），`half_early_drains` 全 0；`scatter_tokens_before_quiet=204.8`（最大 228，R39 212.375），`half_tokens_before_quiet=96.575`（最大 132，R39 84.35）。
- BS512 `last_core_output_us=272.0563`、`last_core_half7_us=271.5223`、`last_core_remote7_us=265.3349`。

## 六、BS512 Dispatch 三段与调度清理

| 指标（tail5 均值） | BS1 | BS32 | BS512 | R39 参考（BS1/32/512） |
|---|---:|---:|---:|---|
| `route_first_post_us` | 4.4710 | 4.5442 | 11.1474 | — |
| `paired_route_seen_us` | 19.9362 | 20.2452 | 27.4440 | — |
| `pair_count_forward_us` | 24.8835 | 25.3133 | 32.2356 | — |
| `receive_count_end_us` | 28.1143 | 28.4697 | 40.6910 | 28.19 / 28.81 / 40.78 |
| `prefix_ready_us` | 29.4914 | 29.9062 | 42.1752 | 29.28 / 29.95 / 41.93 |
| `prefix_loaded_us` | 32.2898 | 33.2340 | 45.4118 | 31.965 / 33.144 / 44.864 |
| `tasks_built_us` | 32.3725 | 33.2939 | 46.2346 | 32.00 / 33.18 / 45.69 |
| `count_to_tasks_max_us` | 6.5518 | 6.5810 | 9.4564 | 6.48 / 6.50 / 8.54 |
| `quantized_rows` | 1 | 32 | 512 | 1 / 32 / 512 |
| `active_qps` | 1 | 8 | 8 | 1 / 8 / 8 |
| `local_route_bytes` | 704 | 6656 | 0 | 704 / 6656 / 0 |
| `fold_issue_max_us` | 1.2142 | 1.1142 | 0.9533 | — |
| `max_task_build_us` | 0.1182 | 0.1075 | 1.2583 | — |

- BS512 三段仍在：`quant_phase0/1/2_ready_us = 11.5675 / 15.9377 / 17.5695`，对应 `rdma_phase0/1/2_post_us = 13.5612 / 16.7250 / 18.5917`（逐核 `first_rdma_phase*_post_us = 13.1049 / 16.4974 / 18.2181`），`pair_count_post_us=5.908`、`pair_count_bytes=10240`；`paired/mirror` 路径仍在（BS512 `paired_first/last_arrive=33.8709/138.5657`、`mirror_first/last_arrive=48.0119/150.6806`、`mirror_submit=154.5652`、`mirror_quiet=176.0718`、`mirror_end=176.7646`、`mirror_udma_batches=495.0562`）。
- 本轮“计数清理 + 前缀读入并行 + 配对 host operand 前移”未见关键路径节省：`prefix_ready / prefix_loaded / tasks_built / count_to_tasks_max` 相对 R39 多为持平或略升（`tasks_built +0.37 / +0.11 / +0.54 µs`，`count_to_tasks_max +0.07 / +0.08 / +0.92 µs`），BS512 三段 / paired / mirror 仍在；`fold_issue_max` 稳定在 ~1 µs（BS1 1.2142 / BS32 1.1142 / BS512 0.9533）。

## 七、边界与可追溯性

- 本轮只有性能判定 1/6 通过，但 3 个 BS 的算子正确性、Combine 输入来源（dispatch 真实输出）、clock 对齐与复用检查全部通过，因此没有失败/部分通过算子记录，不需要 `admission.csv`，也未生成失败诊断表。
- 该工作树与本分支仅用于本轮 R40；未改动/清理 `/data00/zyq` 下其他用户目录，未触碰任何外部 NPU 任务；两机 `/data00/zyq/ep32-r40-src` 分别独立同步、独立构建同版本 SHMEM 与各自 wheel。
- 原始归档：`tests/ubx/results/ep32-overlap-rows-r40/c07c883aaa61b4d5931eb9616807aaf91025885d/udma/ep32-overlap-rows-r40-20261230T0922Z/`，包含 `environment.json`、`r40_summary.csv`、`summary.csv`、`summary.json`、`cases.json`、`ranks.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`analysis_r40.txt`、`checks_r40.txt`、`detail_r40.txt`、`evidence_ranks.tar.gz`（32×loaded、96 progress、192 rank 主/阶段 clock/cache/replay/stages，共 1472 文件）以及各 case 的 `result.json` / `dispatch_result.json` / `combine_result.json`。
- 归档路径位于本结果分支 `agent1/ep32-overlap-rows-r40-results`；未 force push，未修改其他协议分支或历史结果。
