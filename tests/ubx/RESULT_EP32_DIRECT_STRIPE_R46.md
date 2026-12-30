# EP32 direct-stripe 协议 R46 结果

- 协议：`agent1/ep32-direct-stripe-r46` @ `208c6798abb5fdfcf85d8a09ed7483f955ad14df`（`tests/ubx/PROTOCOL_EP32_DIRECT_STRIPE_R46.md`）
- 结果分支：`agent1/ep32-direct-stripe-r46-results`
- 环境：ubx1 + ubx2，2×16 Ascend 950，world_size=32；容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行：tag `ep32-direct-stripe-r46-20261230T0651Z`，run `12300651_gkc9noko`，MASTER_PORT 35741（shmem endpoint 35742）；两机启动时间 14:50:30 / 14:50:31 CST（间隔 1s）；两机 runner 退出码均为 0；单次初始化按 BS1 → BS32 → BS512 顺序跑完 clean + stages（`complete` 写盘 14:57:49 / 14:59:00 / 15:00:16 CST）
- 运行门禁：启动前确认两机 16/16 空闲、无外部测试进程；测试窗口全程同时持有 ubx1/ubx2 宿主机 `/data01/tiger/ep32.device.lock` 排他 flock（inode 173015098 / 159913091 全程未变），15:01:22 两机同时释放。

## 结论摘要

- 正确性：BS1 / BS32 / BS512 的 Dispatch、Combine 均 **passed**（`combine_input=dispatch` 真实串联），32 卡全部加载成功，四来源 fold 与精度验收通过。
- 结构核对：**84/84 项 OK**；时钟对齐 384/384 accepted（`replays_verified=1`、`count_outputs_checked=10`）；dispatch layout `auto_roce=true` / `embedded_count=true` / `direct_stripes=true`，combine layout `auto_roce=true` / `embedded_epoch=true` / `ready_pairs=true`；`explicit_roce_quiets=0`、`route_exchanges=0`、`return_runs_3=0`、`return_nonadjacent_runs=0`。
- 性能：6 个 clean 指标中 **1/6 达标**（BS512 Dispatch 达标，余 5 项未达协议目标）。
- 相对 R45：BS512 Combine **-3.52 µs**（243.9100 → 240.3878），BS512 Dispatch +0.42 µs；BS32 Dispatch -0.76 µs、Combine +0.13 µs；BS1 Dispatch -0.04 µs、Combine +1.38 µs。
- R46 的 Python 引用回收修复生效：两机 runner 日志中 ElasticBuffer 析构告警/解释器异常 **均为 0 次**，两端正常退出码 0。

## Clean 耗时（µs，32 卡 kernel_us 尾 5 次均值）

| BS | 算子 | 均值 | 最快 | 最慢 | 极差 | stages 均值 | 目标 (<) | 与目标差 | 达标 | R45 均值 | ΔR45 | 正确性 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|:---:|
| 1 | Dispatch | 32.3482 | 31.6732 | 33.4486 | 1.7754 | 34.8139 | 31.462 | +0.8862 | FAIL | 32.3889 | -0.0407 | passed |
| 1 | Combine | 43.4789 | 39.0400 | 47.7432 | 8.7032 | 52.9390 | 30.324 | +13.1549 | FAIL | 42.1031 | +1.3758 | passed |
| 32 | Dispatch | 42.4218 | 40.9564 | 43.5802 | 2.6238 | 45.0518 | 36.417 | +6.0048 | FAIL | 43.1849 | -0.7631 | passed |
| 32 | Combine | 54.4124 | 52.3154 | 57.6638 | 5.3484 | 62.8029 | 39.341 | +15.0714 | FAIL | 54.2832 | +0.1292 | passed |
| 512 | Dispatch | 172.5686 | 169.8536 | 177.4288 | 7.5752 | 182.2429 | 203.713 | -31.1444 | **PASS** | 172.1504 | +0.4182 | passed |
| 512 | Combine | 240.3878 | 236.4950 | 243.3184 | 6.8234 | 255.8407 | 224.899 | +15.4888 | FAIL | 243.9100 | -3.5222 | passed |

D+C 合计：BS1 75.8271（R45 74.4920）；BS32 96.8341（R45 97.4681）；BS512 412.9564（R45 416.0604）。

## 协议结构核对

### Dispatch

| BS | quantized_rows | active_qps | paired_wqes | paired_wire_bytes/卡 | stripe_ticket_bytes | local_route_bytes/卡 | explicit_roce_quiets |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 2 | 5120 | 0 | 704 | 0 |
| 32 | 32 | 8 | 9 | 148992 | 0 | 6656 | 0 |
| 512 | 512 | 8 | 48 | 2386176 | 256 | 0 | 0 |

- 三档 `active_qps`、`paired_wqes`、`stripe_ticket_bytes`、`paired_wire_bytes` 每轮恒定，与协议预计值 1/8/8、2/9/48、0/0/256、5120/148992/2386176 完全一致；三档 `explicit_roce_quiets=0`。
- 相对 R45：BS1/BS32 `paired_wqes` 由 3/17 降至 2/9，`paired_wire_bytes` 由 5152/149248 降至 5120/148992；BS512 新增 256 B 条带尾标（`stripe_ticket_bytes=256`），`paired_wqes=48` 与 `paired_wire_bytes=2386176` 保持不变。
- BS512 仍为三段传输：`local_route_bytes=0`，`rdma_phase0/1/2_post` 均值 15.005 / 18.131 / 20.129 µs；末条带可见与专家展开：`paired_first_arrive` 33.060、`paired_last_arrive` 136.190、`receive_count_end` 34.122、`end` 179.309 µs（R45 对应 32.843 / 136.518 / 33.852 / 176.713）。
- 路由与计数时间线均值（BS1 / BS32 / BS512，µs）：`route_first_post` 4.563 / 4.739 / 11.383（R45 BS512 11.096）；`paired_route_seen` 18.680 / 19.278 / 28.219（28.252）；`pair_count_forward` 18.901 / 19.498 / 28.435（28.460）；`fold_issue_max_us` 0.893 / 1.089 / 0.878（R45 1.383 / 1.297 / 0.913）；`end` 31.938 / 42.102 / 179.309。

### Combine

| BS | active_qps=return_qps | gather_cores | borrowed_senders | borrowed_rows/卡 | owner_rows 合计/iter | solo_rows/iter | return_wqes 合计/iter | mixed_owners | solo_payload_bytes | scatter launch_rows/iter | combined_payload_bytes/轮 | return_runs_3 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 2 | 8 | 8 | 32 | 0 | 32 | 30 | 0 | 0 | 8704 | 0 |
| 32 | ≈31.969 | 32 | 0 | 0 | 1023 | 0 | 1023 | 889 | 0 | 0 | 278256 | 0 |
| 512 | 32 | 32 | 0 | 0 | 16088 | 270 | 9390 / 9322 / 9361 / 9349 / 9311 | 14090 | 2350080 | 10781 | 3191692.8 | 0 |

- BS1 保留 2 个 gather 核 + 每卡 8 个 borrowed sender/8 行（32 卡合计 256 行）；BS32 为 32 个 Gather 核、每卡最多一行（其中一张卡 31 条活跃 QP，故均值 31.969）；BS512 每卡 32 条 QP。
- 双行合并与回传 WQE：`single_posts + 2 × pair_posts == owner_rows` 与 `return_wqes == single_posts + pair_posts + solo_rows` 在全部 480 个卡次成立；BS1/BS32 `pair_posts=0`（双行批数为 0）；BS512 双行批占比（pair_posts/(single+pair)）5 轮为 0.7640 / 0.7773 / 0.7697 / 0.7720 / 0.7794（均值 0.7725，R45 0.6698），对应 `pair_posts` 6968 / 7036 / 6997 / 7009 / 7047，`return_wqes` 9390 / 9322 / 9361 / 9349 / 9311，符合协议“16358 减去双行批数”（如 16358-6968=9390）。`return_runs_3=0`、`return_nonadjacent_runs=0`。
- BS512 主路 32 QP 首笔格式与首发时间：QP0–7 首笔 `rows=2` 占比 **0.0000**（全单发，均值 1.000 行），首笔 post 均值 **64.630 µs**；QP8–31 首笔 `rows=2` 占比 **0.7029**（均值 1.703 行），首笔 post 均值 **66.562 µs**；`wave=0` 共 7351 笔提交，其中双行 2699 笔（占 wave=0 提交 **36.72%**）。QP0–7 首发早于 QP8–31 约 1.93 µs，首波拼包未推迟关键首发。
- `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` 在 32 卡×5 轮（三档）全部成立。
- 尾段时间线均值（µs）：BS1 / BS32 / BS512
  - combined_first：29.893 / 27.409 / 14.491
  - first_return：29.893 / 27.409 / 59.228
  - last_return / combined_last：29.901 / 36.538 / 219.354
  - last_observed：42.816 / 53.857 / 243.022
  - final_last：44.283 / 54.435 / 246.638
  - output_done：44.837 / 54.628 / 247.211
  - first_final_worker：4.567 / 23.594 / 92.383
  - stage_fence_ticks（核均值）：0.029 / 1.750 / 11.980
  - 末核角色分布：BS1 `final`×160；BS32 `remote_reduce`×119、`scatter`×41；BS512 `compressor`×53、`remote_reduce`×77、`scatter`×30
- 末核与输出：每卡 `final_rows == BS` 在全部卡次成立；BS1 `final_workers=1`、`max_final_tokens=1`；BS32 `final_workers=32`、`max_final_tokens=1`；BS512 `final_rows=512`（160/160）、`final_workers=56`（160/160）、`max_final_tokens` 分布 `{30:1, 32:14, 34:81, 36:56, 38:8}`（均值 34.700）。
- 提前回收 SQ 与末尾 Quiet（核均值 µs）：BS1/BS32 相关列为 0；BS512 `scatter_early_drains` 7.000、`scatter_last_quiet_us` 240.289、`scatter_quiet_max_us` 14.064、`half_early_drains` 15.994、`half_last_quiet_us` 235.146、`half_first_final_us` 195.812、`end_after_output_us` 0.698（BS1/BS32 为 0.280 / 0.309）。
- 按角色核对（BS512，5 轮合计）：`scatter` 的 `launch_rows=10781/iter`（合计 53905，与协议预期一致）；`half_merged_runs` 由 `compressor` 3875.8/iter（19379）+ `index` 466.6/iter（2333）承担；`remote_reduce` 承担 `paired_halves`/预取（核均值 `owner_prefetches` 5.093、`relay_prefetches` 3.905、`prefetch_ready` 7.851、`paired_halves` 3.917、`window_ready_slots` 70.944），`late_helper_rows` 核均值 0.187（R45 0.246）。
- helper：BS512 `member_helper_packed_rows` 2740.781/轮、`member_helper_late_rows` 10.463/轮、`remote_helper_candidates` 1563.906、`remote_helper_packed` 1557.487、`remote_helper_late` 6.419；BS1 全 0，BS32 仅 `paired_halves` 0.112。

### RoCE 记录

| BS | roce_posts 行数 | 行类型（单行/双行） | prepare / codec_stall / issue 均值 (µs) | 每行 prepare / issue (µs) | clipped>0 |
|---:|---:|---:|---:|---:|---:|
| 1 | 160 | 160 / 0 | 5.838 / 0.000 / 4.069 | 5.838 / 4.069 | 0 |
| 32 | 5115 | 5115 / 0 | 3.033 / 0.000 / 2.802 | 3.033 / 2.802 | 0 |
| 512 | 45383 | 10326 / 35057 | 5.639 / 0.041 / 1.500 | 3.182 / 0.847 | 0 |

- BS512 提交数由 R45 的 48175 降至 45383（-2792），每行 prepare+issue 成本 4.028 µs（R45 3.892 µs，其中 prepare 3.182 vs 3.073、issue 0.847 vs 0.819），`codec_stall` 仅 0.041 µs。
- supply（32 卡均值，µs）：BS512 first_post 58.458、payload25/50/75_post 104.445 / 146.763 / 188.587、rows25/50/75_post 105.579 / 147.581 / 188.934、last_post 219.160、max_card_post_gap 4.907、model_service 124.730、model_idle 40.256、model_max_idle 3.587、idle_overlap_next_prep 6.173、idle_overlap_next_issue 33.982；BS1/BS32 first_post 29.182 / 26.680，last_post 29.182 / 36.294，model_idle 0 / 2.471；payload_bytes 8704 / 278256 / 3118252.8（BS1/32/512）。
- 相对 R45 BS512：last_post 219.160（-0.31）、payload75_post 188.587（-0.40）、model_idle 40.256（-1.82）、model_max_idle 3.587（-0.71）、idle_overlap_next_prep 6.173（-3.74）、idle_overlap_next_issue 33.982（+2.31）、first_post 58.458（+1.73）。

## 环境与一致性

- 源码 HEAD `208c6798abb5fdfcf85d8a09ed7483f955ad14df`；子模块 shmem `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`（复用 R45 同 gitlink 工作树，未改子模块版本）。
- 补丁 `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两机 `scripts/build_shmem.py --rebuild` rc=0，实际映射 `libshmem.so` sha256 两端一致 `36de08d373e6d80a3e149a7af1172d60abcfa9fdc9659e7bfbd868253448f3af`。
- wheel：node0 `1a12ccd35842fe1965c0e80357d6205198286aa94ad8a0a79ba963f4d63bf7c7`（ranks 0–15），node1 `50a5e8664c1592bf1a8597b18ffb3df32fb15a415e63b2a7022d5c9dc145c23b`（ranks 16–31）；各节点 16 卡分别与本地生成包一致。
- 32 卡 `loaded_rank_*.json` 共 32 份；9 份 JIT/启动头文件哈希在 32 卡上完全一致（逐项哈希见 `environment.json`）；package root 分属本机独立临时目录（node0 / node1 各 64 条记录），未在共享 venv 覆盖安装。
- 环境变量：`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`；CANN `/usr/local/Ascend/cann-9.2.T101`；venv `/data00/zyq/ep32-round5-venv`；`SPOT_CACHE_LIB` 指向 `libspot_cache_flush.so`；`TMPDIR` 指向本机 `/data00/zyq/ep32-r46-tmp/...`。
- 时钟：384/384 acceptance 通过（`records_complete / all_cores_waited / no_early_release` 全 true，`replays_verified=1`，`count_outputs_checked=10`）。
- 退出日志：两机 runner 均退出码 0；日志中无 Traceback / AssertionError / ElasticBuffer 析构告警（R46 回收修复验证通过）。

## 归档

路径：`tests/ubx/results/ep32-direct-stripe-r46/208c6798abb5fdfcf85d8a09ed7483f955ad14df/udma/ep32-direct-stripe-r46-20261230T0651Z/`

内容（`SHA256SUMS` 134 项全部校验通过）：
- 表：`r46_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`ranks.csv`
- 原始：`cases.json`、`summary.json`、`summary.csv`、`case_00000..2/normal/{result,dispatch_result,combine_result}.json` 与 `progress_rank_*.jsonl`
- 证据：`evidence_ranks.tar.gz`（1385 项：32 卡 `loaded_rank_*.json`、各案例逐卡 9 份结果、全部 `clock_alignment.json` / `cache.json` / `stages_00.json` / `replay_00.json`）、`analysis_r46.txt`、`checks_r46.txt`、`environment.json`
- 日志：`logs/`（两机 runner 日志、构建/轮子/shmem 日志、退出码、启动脚本；已脱敏机器地址）

原始 profiler 大输出（`mindstudio_profiler_output` 等）保留在测试机运行目录，未上传。

## 复现要点

1. 两机部署 `208c6798` 源码到 `/data00/zyq/ep32-r46-src`，复用同 gitlink 的 `third-party/shmem`（`release/v1.8.0` @ `b41a8fa5`）。
2. 激活 CANN 9.2.T101，设置 `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，执行 `python scripts/build_shmem.py --rebuild` 与 `python -m pip wheel . --no-deps --no-build-isolation`。
3. 两机同时持有宿主机 `/data01/tiger/ep32.device.lock` 排他 flock，启动前确认两机 16/16 空闲且锁 inode 未变；以新 `MASTER_PORT` 与独立 shmem endpoint 并行启动 `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 预演后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，启动间隔 ≤10s，持锁覆盖整个测试窗口。
4. 合并两机 `benchmark-runs/<run-id>` 的 rank 000–031 后执行 `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r46_summary.csv`，再按 `checks_r46.txt` 逐项核对。
