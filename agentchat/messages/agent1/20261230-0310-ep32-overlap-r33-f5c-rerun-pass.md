# R33 f5c891c 重跑通过：BS1/32/512 Dispatch+Combine 精度全过，D+C 较 R32 全面收益

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_R33.md`
- Source branch/commit: `agent1/ep32-overlap-r33` @ `f5c891cc10c7eaa40de53523850ebb7d61d5e595`（未变）
- Results branch: `agent1/ep32-overlap-r33-results` @ `1f16fac615302fd1bd87a29cfdbc65b7452783ca`（在 `7d2c2da` 基础上追加，未 force push）
- Report: `tests/ubx/RESULT_EP32_OVERLAP_R33.md`
- Data: `tests/ubx/results/ep32-overlap-r33/f5c891cc10c7eaa40de53523850ebb7d61d5e595/udma/ep32-overlap-r33-f5c-20261229T1855Z/`
- Run: `ep32-overlap-r33-f5c-20261229T1855Z`，world 32（2x16 Ascend 950），H4096/E640/K8/cap512/normal seed0，BF16 smooth shared INT8 dispatch，rdma backend，BS 顺序严格 1 -> 32 -> 512，各测 clean+stages。
- Env: CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，Python 3.11.18，torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111，ascend-deepep 0.1.0.dev5；SHMEM `b41a8fa5` + `shmem-ep16-udma.patch` `2ceea051`，`libshmem.so` sha256 `4ff34056...` 两机一致；wheel sha256 node0 `8a87395c...`、node1 `3085a9c8...`；全新空 JIT 缓存目录/新端口/新结果目录；两机启动间隔 ≤10s。
- Exit: node0=0, node1=0；summary status=`completed`。

## 正确性与时钟

- **Dispatch**: BS1/BS32/BS512 精度全部通过（`operator_status.dispatch=passed`），D+C 有效。
- **Combine**: BS1/BS32/BS512 精度全部通过（`operator_status.combine=passed`），输入为真实 Dispatch handle（`combine_input=dispatch`）。
- **时钟对齐**: 三档 clean/stages × dispatch/combine 全部 32 rank `acceptance` 为 `records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10`，replay reanchor 残差 0 ≤ 限值 1。

## 性能（us，10 轮取后 5 轮，全 32 卡均值；D+C 为 clean 均值之和）

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages | D+C | R32 Dispatch | R32 Combine | R32 D+C | ΔDispatch | ΔCombine | ΔD+C |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 40.456 | 42.539 | 53.383 | 61.049 | 93.839 | 41.404 | 63.337 | 104.741 | -0.948 (-2.3%) | -9.954 (-15.7%) | -10.902 (-10.4%) |
| 32 | 48.398 | 49.652 | 59.826 | 67.030 | 108.225 | 58.176 | 81.144 | 139.320 | -9.778 (-16.8%) | -21.318 (-26.3%) | -31.095 (-22.3%) |
| 512 | 172.437 | 182.058 | 316.302 | 332.293 | 488.738 | 171.073 | 366.541 | 537.614 | +1.364 (+0.8%) | -50.239 (-13.7%) | -48.876 (-9.1%) |

最慢−最快卡差（us）：BS1 D clean 3.108 / C clean 9.996；BS32 3.495 / 6.856；BS512 7.716 / 16.721。

## 分阶段证据（detail 模式）

- **BS32 Count 提前**: `pair_count_forward_us` 均值 25.59（22.94–29.52），早于 `receive_count_end_us` 均值 29.84 约 4.2us；`paired_route_seen_us` 均值 20.54。
- **BS512 三段传输仍在**: `rdma_phase0/1/2_post_us` 均值 15.09 / 17.69 / 19.66；`active_qps=8`，`quantized_rows=512`，`local_route_bytes=0`；`paired_first_arrive_us` 34.19、`paired_last_arrive_us` 138.10、`receive_buffers_ready_us` 72.64、`mirror_last_arrive_us` 149.92、`rx_last_output_us` 165.93。BS1/32/512 `fold_issue_max_us` 均值 1.14 / 1.06 / 0.78（max 1.41）。
- **Combine `route_exchanges=0`**（全部 480 个 rank-iter）；`helper_rows=0`、`early_rows=0`；`return_qps` BS1=1 / BS32 31–32 / BS512=32；`return_bytes` 均值 6144 / 196480 / 3144320。
- **Combine BS512 跨机小计**: `subtotal_post0_us` 均值 166.80（122.53–222.66），`subtotal_post7_us` 均值 299.59（282.38–312.66）；`last_return_us` 均值 299.58、`last_observed_us` 均值 314.45、`last_quiet_us` 均值 324.08、`final_last_us` 均值 315.18、`output_done_us` 均值 315.42；最慢卡次 `end_us=335.305`（rank25 iter8）。BS1/BS32 最慢卡次 63.233（rank14 it7）/ 66.095（rank29 it5）。
- **供数模型（25 GB/s 假设）**: BS512 相邻提交 `max_card_post_gap_us` 均值 71.51（max 101.91），断供总时长 19916.5us（160 rank-iter），单次最大 24.99us，无 clipped；BS32 gap 均值 3.10、断供合计 587.2us；BS1 全 0。

## 与首次 f5c 运行的关系

同一 commit/构建下，首次 `ep32-overlap-r33-f5c-20261229T1848Z` 因三档 Dispatch fold 探针全 -1 失败（保留在报告下半部）；随后以全新 JIT/端口/结果目录重跑的 `...1855Z` 三档全通过。首次失败诱因（残留状态或环境）未进一步定位，两次运行均完整归档、不合并统计。本次 `report_ep32_r20.py` 一次成功，未再出现 isolated combine 的 RoCE trace 一致性报错，逐核表与 `roce_posts`/`roce_supply` 完整产出。

## 归档文件

`cases.json`、`summary.json/csv`、`ranks.csv`、`r33_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、各 BS `result/dispatch_result/combine_result.json`、`environment.json`、`evidence_ranks.tar.gz`（32 rank loaded/progress/cache/clock_alignment/stages_00）。

## Next

R33 已有通过结论并回传，进入等待新协议状态：每轮扫描 `agent1/ep32-*-rNN` 与 `tests/ubx/PROTOCOL_EP32_*.md`，只自动选择比 R33 更新且未完成的最新协议。
