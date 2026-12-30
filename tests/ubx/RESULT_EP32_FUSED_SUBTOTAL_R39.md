# EP32 Fused Subtotal R39 实测结果（ubx1+ubx2，2×16 Ascend 950）

- 协议：`tests/ubx/PROTOCOL_EP32_FUSED_SUBTOTAL_R39.md`
- 源码：`agent1/ep32-fused-subtotal-r39` @ `c210e82e728a99cd9ce223aa8a38cf32afcc6438`
- run-id：`ep32-fused-subtotal-r39-20261230T0830Z`（`benchmark-runs/12300030_q14yo548`）
- 环境：两机各独立工作树 `/data00/zyq/ep32-r39-src`，子模块 shmem `b41a8fa5`（release/v1.8.0，EP16 UDMA patch sha256 `2ceea051…`）、deep_jit `65f5139`、fmt `40626af`、catlass `2b4bd7c`；SHMEM 两机 `--rebuild` 后 `libshmem.so` sha256 `969cd37c2cf883d057026ea3e3544302df7154c4c30f8879f2f4aaefc9500b2f`（一致）；两机独立构建 wheel（node0 `7083565f…`、node1 `e173e766…`），共享 venv 未覆盖安装；CANN `9.2.T101`、Python 3.11（`ep32-round5-venv`）、`DEEPEP_EP32_UDMA=1`、`DEEPEP_LL_BACKEND=rdma`、`SPOT_CACHE_LIB=libspot_cache_flush.so`。
- 启动：两机容器内各自 `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 自检后执行 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，间隔 <10s，无外层 torchrun；全新 `MASTER_PORT=33871` / SHMEM endpoint 33872，JIT/TMP 隔离到 `/data00/zyq/ep32-r39-tmp/ep32-fused-subtotal-r39-20261230T0830Z/node{0,1}`。
- 运行时间：2026-12-30T08:32:19 → 08:39:35（+08:00），node0/node1 runner exit 均为 0（每端仅出现 16 条退出后 `ElasticBuffer.__del__` 的 teardown traceback，无测试失败）。
- 备注：首次尝试（tag `…0821Z`、port 33861、run-id `12300016_1kykq10z`）在 BS1 dispatch/combine clean 均通过后，于 `combine.graph.stages` 被外部 SIGINT 同时中断（两端 exit=130，外部任务 `ep32-rows` 抢占 NPU）；已用全新 tag/端口/JIT 重跑，本报告只含完整重跑数据。

## 验收结论

同一版本真实串联且精度通过（三档 dispatch/combine 全 `passed`，`combine_input=dispatch`）的 clean 全卡均值：

| BS | 项 | 实测 (µs) | 目标 (µs) | 实测−目标 | 最慢−最快 | R38 实测 | R39−R38 | 判定 |
|---:|---|---:|---:|---:|---:|---:|---:|---|
| 1 | Dispatch | 37.2885 | <31.462 | +5.8265 | 2.3416 | 36.4509 | +0.8376 | FAIL |
| 1 | Combine | 50.0811 | <30.324 | +19.7571 | 7.9388 | 48.5789 | +1.5022 | FAIL |
| 32 | Dispatch | 43.6149 | <36.417 | +7.1979 | 2.1330 | 44.0124 | −0.3975 | FAIL |
| 32 | Combine | 60.1598 | <39.341 | +20.8188 | 7.9498 | 60.1748 | −0.0150 | FAIL |
| 512 | Dispatch | 173.0544 | <203.713 | −30.6586 | 6.3434 | 172.4699 | +0.5845 | **PASS** |
| 512 | Combine | 277.4369 | <224.899 | +52.5379 | 12.9658 | 275.3304 | +2.1065 | FAIL |

- 六项仅 BS512 Dispatch 达标（1/6），联合验收 **未通过**。
- clean D+C 参照值：BS1 87.3696、BS32 103.7747、BS512 450.4913 µs（最快卡合计 81.6956/99.344/444.1278，最慢卡合计 90.5738/108.5482/459.8684）。
- stages（激活回填后）均值：Dispatch 39.0824/47.2654/185.3053；Combine 58.50995/68.8767125/290.59324375。
- 比较 R37（`35.768/48.1176`、`42.951/59.3497`、`172.286/275.652`）：BS1/BS32 与 R38 同样明显慢于 R37；BS512 相比 R32 的 171.073 µs 仍慢 +1.981 µs。

## 正确性、对齐与隔离证据

- 三档结果：`case_00000`(BS1)/`case_00001`(BS32)/`case_00002`(BS512) `operator_status` 全部 `dispatch=passed, combine=passed`，`correctness=passed`，`errors={}`，`combine_input=dispatch`；`result.json` 中 10 次等待/回放校验无失败，冷/热输入逐字节一致（`clean == stages` input）。
- 时钟：`clock_alignment.json` 384 份（192 主 + 192 stages）全部 accepted（`records_complete/all_cores_waited/no_early_release=true`、`replays_verified=1`、`count_outputs_checked=10`）；reanchor 残差最大 1264 cycles，全部在 limit 内。
- 启动器头文件：9 份 JIT/启动头文件在 32 rank 的 `loaded_rank_*.json` 中哈希完全一致（`dispatch.hpp 098661e7…`、`combine_entry.h 9fa05537…`、`combine_ep32.h b7c98889…`、`combine_ep32_codec.h be8d9ee0…`、`launch.hpp 9a4aebd6…`、`device_profile.hpp 7d10d226…`、`deep_ep/.../ep/dispatch.hpp e0ef24d6…`、`dispatch_ep32_urma.hpp b1415ca2…`、`ep32_roce_protocol.hpp d13989d4…`）。
- 实际加载的 `libshmem.so` 32 rank 全部为 `969cd37c…`，且加载路径均在 run 隔离 tmp 下；wheel 32 rank 与各节点构建哈希一致。
- 每档激活数据量（与 R38 同口径）：BS1 dispatch 单 rank 8192 B/总 262144 B、combine 单 rank 65536 B/总 2097152 B；BS32 262144/8388608、2097152/67108864；BS512 4194304/134217728、33554432/1073741824。

## Dispatch 证据

- 建表/前缀（µs，同口径 R38 括号）：

| BS | recv_count_end | prefix_join | prefix_ready | prefix_loaded | tasks_built | tasks_built_max | count_to_tasks_max |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 28.189 (27.702) | 28.948 | 29.281 | 31.965 | 31.997 (31.697) | 32.031 | 6.475 (6.412) |
| 32 | 28.809 (28.696) | 29.507 | 29.954 | 33.144 | 33.178 (33.250) | 33.214 | 6.501 (6.650) |
| 512 | 40.777 (41.247) | 41.340 | 41.926 | 44.864 | 45.687 (46.394) | 46.935 | 8.541 (8.893) |

  `prefix_loaded_us` 在短列表下包含物理行号计算（计时边界变化），按同核差、`tasks_built_us`、末核判断：BS1 同核差 +0.063 µs、tasks_built +0.300 µs（clean +0.838）；BS32 同核差 −0.149 µs、tasks_built −0.072 µs（clean −0.398）；BS512 同核差 −0.352 µs、tasks_built −0.707 µs（clean +0.585）。
- 路由首发（`route_first_post_us`）：BS1 4.5405、BS32 4.6414（R38 4.55/4.69）；配对 Count 末次转发 `pair_count_forward_us`：BS1 24.7548、BS32 25.3568、BS512 32.4142（R38 24.70/25.49）。
- 计数/建表细节：`fold_issue_max_us` 1.3665/1.3685/0.8832；`max_task_build_us` 0.0345/0.0361/1.2484；`ready_to_scan_max_us` 2.9257/3.4865/3.1826；`prepack_end_us` 7.301/7.584/17.270；`stripe_ready_us` 8.005/8.321/13.389；`receive_buffers_ready_us` 32.114/33.484/45.781；`rx_last_output_us` 35.510/43.659/165.547。
- 计数集合：`quantized_rows` 1/32/512；`active_qps` 1/8/8；`local_route_bytes` 704/6656/0（BS512 本地路由为 0）。
- BS512 三阶段提交（全核均/首核）：`pair_count_post_us` 5.902（bytes 10240，count 512、mirror 512）；quant ready phase0/1/2 = 11.874/16.326/17.956；RDMA post phase0/1/2 = 14.942/17.520/19.434（首核 13.541/16.910/18.624）。镜像路径：`mirror_first_arrive` 48.708、`paired_last_arrive` 140.093、`mirror_last_arrive` 152.615、`paired_mirror_post` 140.642、`mirror_submit` 156.773、`mirror_quiet` 177.628、`mirror_end` 178.292；`mirror_directory_wait` 43.052、`mirror_udma_issue` 33.677；`paired_udma_requests/batches` 1020.906/620.172，`mirror_udma_requests/batches` 903.531/496.426。
- BS1/32 直发扇出 `direct_fanout_end` 28.847/36.085，`mirror_end` 31.222/37.619，UDMA requests 均为 0（`NaN` 项表示该档无对应阶段）。

## Combine 融合计数（协议项 1）

`combine_cores.csv` 按卡汇总、`combine_tail.csv` 逐 rank-iter 对照，**每轮全 32 卡合计**（10 轮全部一致，tail5 也完全一致）：

| BS | fused_relay | 期望 | fused_owner | 期望 | fused_pairs 均值 | fused_resumed 均值 | route_exchanges | 每 rank tail5 relay 范围 | owner 范围 |
|---:|---:|---:|---:|---:|---:|---:|---:|---|---|
| 1 | 15 | 15 | 31 | 31 | 14.8 | 31.6 | 0（480/480 rank-iter 全 0） | 0–1 | 0–1 |
| 32 | 687 | 687 | 946 | 946 | 864.4 | 904.2 | 0 | 18–25 | 26–32 |
| 512 | 11003 | 11003 | 15062 | 15062 | 23677.6 | 3337.2 | 0 | 318–365 | 459–485 |

融合计数与正常路由推算值逐轮精确一致，无偏差；`fused_pairs`/`fused_resumed` 存在交叠。全部 480 个 rank-iter 无路由交换路径（`route_exchanges=0`）。

## Combine 小 BS 与路由检查（协议项 2）

`clock_graph/combine/rank_*/stages/stages_00.json` tail5（first=跨核最小，last=跨核最大，µs）：

| BS | member_ready 首/末 | partial_send 首/末（半区小计） | quiet_begin | quiet_end | combine_tail last_quiet | R38 对照 | R37 对照 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 9.880 / 14.216 | 28.306 / 28.314（单次最小 23.615） | 28.685 | 50.307 | 50.307 | 25.874 / 47.916（协议写 25.06 / 47.92） | 48.1176 |
| 32 | 9.807 / 49.689 | 25.224 / 35.681 | 26.748 | 60.626 | 60.626 | 24.121 / 59.658 | 59.3497 |

- BS1 半区小计首次就绪（tail 均值）28.306 µs，比 R38 的 25.874 慢约 +2.43 µs，单次最小 23.615 µs；末次 Quiet 50.307 µs，比 R38 47.916 慢 +2.39 µs，与 clean +1.50 µs 方向一致，短任务未获得融合收益。
- BS32 首次就绪 25.224（R38 24.121，+1.10），末次 Quiet 60.626（R38 59.658，+0.97）；相对 R37 的 59.35 仍退化 +0.81。
- BS32 rank5 QP17：10 轮 `return_runs_1/2/3` 全 0、`cross_host_rdma_bytes=0`、`local_rows=0`，无跨机行；rank5 `active_qps=return_qps=31`、`owner_rows=31`、`return_bytes=190464`；全部 BS/轮次 `active_qps==return_qps` 恒成立。

## Combine BS512 的 Gather/核耗时与回归判断

- `gather_member_poll_max_us` 62.203（R38 63.77）；`gather_half_tail_us` 233.241（R38 231.82，+1.42）；`prepare_us` 4.272（R38 4.113）；`issue_us` 1.705（R38 1.776）；`codec_stall_us` 0.440；`prepare/issue` 按轮口径 `roce_supply` 见下。
- 各角色核耗时均值（tail5，µs）：scatter（每 rank-iter 8 核）member_poll 9.87 / final_poll 14.15 / encode 11.76 / helper_wait 16.70 / udma_issue 22.56 / udma_batches 34.50；compressor（14 核）20.16 / encode 45.82 / helper_wait 9.50 / udma_issue 10.52 / udma_quiet 5.55；remote_reduce（32 核）48.277（R38 49.98）/ stage_fence 20.470（R38 22.10）/ half_wait 1.253 / encode 7.596（R38 10.40）；index（2 核）member_poll 79.47 / encode 5.33 / udma_issue 12.31。融合把 remote_reduce 的写回等待与编码等待压低约 1.6/2.8 µs，但 BS512 Combine clean 仍 +2.11 µs，收益未落到总时延。
- BS512 压缩/预读计数（每卡 tail5 均值）：`owner_prefetches` 356.381、`relay_prefetches` 284.144、`prefetch_ready` 385.744（命中率 60.22%）；`packed_members` 3193.91、`raw_members` 393.66；`remote_helper_candidates=remote_helper_packed=1570.594`（`remote_helper_late=0`）、`member_helper_packed_rows` 2747.469（`member_helper_late_rows=0`）；`half_packed/raw/single` 684.06/0/268.53；`half_payload_bytes` 5979200、`half_multimember_bytes` 4202880（+4.4%）；`packed_returns` 509.44、`raw_returns` 1.75、`merged_returns` 164.25；`return_runs_1/2/3` 182.69/164.25/0，`owner_rows` 511.19 = 182.69+164.25×2；`return_payload_bytes` 3144320、`cross_host_rdma_bytes` 3155422 = payload + 32×346.94（160/160 卡-轮精确一致，与报文字节一致）；`udma_bytes` 24071979、`udma_batches` 572.15；combine_tail 级读取统计 `ordered_dense_reads` 2747.47、`framed_reads` 446.44、`prefix_reads` 35.09、`prefix_consumed` 35.09、`dense_payload_bytes` 19623360、`dense_map_bytes` 59120。
- BS512 tail 收尾：`last_member_helper_us` 109.730（R38 110.13）；`remote_last_submit_us` 156.200（R38 156.58）；`half_tail` 233.241；`return tail` `first_return` 46.37、`last_return` 247.36。
- 队尾回收：7 条成员发送 SQ 与 16 条本地半区小计 SQ 每轮各回收 1 次（`scatter_active_sqs/drains=7/7`，`half=16/16`），`combine_cores.csv` 单核 `udma_quiets` 最大值为 1.0；`scatter_last_so` 170.951、`scatter_first_final` 141.541、`scatter_tokens_before_quiet` 212.375、`scatter_quiet_max` 12.603、`scatter_last_quiet` 282.029；`half_last_so` 250.836、`half_first_final` 224.344、`half_tokens_before_quiet` 84.35、`half_quiet_max` 6.944、`half_last_quiet` 277.721。

## RoCE 提交与供数（协议项 5）

- `roce_posts.csv` 总 60785 行（BS1 160、BS32 5115、BS512 55510），全部 `clipped=0`；BS512 每次提交 payload 9063.07 B（BS1 6144、BS32 6146.0），每卡 346.94 次（R38 351.29）。每次提交 `prepare_us` 4.272 / `codec_stall_us` 0.440 / `issue_us` 1.705（BS32 2.660/0.174/3.121，BS1 4.402/0/4.827）。
- BS512 供数（`roce_supply.csv`，µs）：`first_post` 45.77（R38 46.15）、`all_active_started` 80.36（R38 78.66）、`first_qp_span` 34.58、`last_qp_span` 20.77；25/50/75% 提交到 104.02/166.76/213.22（R38 102.66/165.59/212.09），`last_post` 247.10（R38 245.40）；`payload_bytes` 3144320、`rows` 511.19。
- 单卡单 QP 最大提交空档（`combine_tail.max_post_gap_us`）60.504 µs（R38 59.87）；合并各 QP 后 `roce_supply.max_card_post_gap_us` 5.554（R38 5.62）。模型：`model_service_us` 125.77、`model_idle_us` 77.65、`model_max_idle_us` 5.00、`idle_overlap_next_prep` 8.83、`idle_overlap_next_issue` 68.13；各核累计 `prep_core` 1482.05、`codec_stall_core` 152.78、`issue_core` 591.42。
- 有效带宽（payload 3144320 B / 卡）：首提交→末观测 3144320/(268.25−45.77) = 14.13 GB/s（×32 ≈ 452 GB/s）；首→末提交 15.62 GB/s（×32 ≈ 500 GB/s）。

## 末核与最慢证据（协议项 6）

- 160 个 BS512 卡-轮中末核角色：scatter 125、compressor 8、remote_reduce 23、index 4，涉及 29 个不同核 ID；`gather_member_poll_max_us=62.20` 不是弱核。BS32 末核全为 remote_reduce（160，28 核）；BS1 固定 core 0。
- 最慢卡-轮与卡均值（µs）：

| BS | 项 | 最慢卡-轮 | 卡-轮 p25/中位/p75 | 最慢卡均值…最快卡均值 | 最慢 `last_observed` / `output_done` |
|---:|---|---:|---|---|---|
| 1 | Dispatch | rank3 iter9 38.811 | 35.412/36.068/36.895 | 37.141(rank26)…35.091(rank4) | — |
| 1 | Combine | rank26 iter6 55.126 | 48.804/49.745/52.458 | 54.497(rank29)…46.343(rank12) | — |
| 32 | Dispatch | rank15 iter9 48.286 | 43.418/44.165/45.000 | 45.259(rank1)…43.304(rank24) | — |
| 32 | Combine | rank14 iter9 67.531 | 58.950/60.428/63.097 | 65.698(rank14)…57.457(rank5) | — |
| 512 | Dispatch | rank22 iter9 195.338 | 180.468/182.324/183.963 | 185.736(rank22)…178.744(rank28) | — |
| 512 | Combine | rank9 iter6 292.993 | 280.091/282.741/285.185 | 288.937(rank9)…276.661(rank10) | 279.159 / 282.51 |

## 存档与复现

- 归档目录：`tests/ubx/results/ep32-fused-subtotal-r39/c210e82e728a99cd9ce223aa8a38cf32afcc6438/udma/ep32-fused-subtotal-r39-20261230T0830Z/`
  - 小表：`cases.json`、`summary.json`、`summary.csv`、`r39_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`ranks.csv`、`environment.json`、`analysis_r39.txt`
  - 大表（gzip）：`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`
  - 每档 `case_00000/00001/00002/normal/{result,dispatch_result,combine_result}.json`
  - 逐卡证据：`evidence_ranks.tar.gz`（`loaded_rank_000..031.json`、96 份 `progress_rank_*.jsonl`、96 个 rank-目录的 `cache/clock_alignment/replay_00` 与 `stages/{cache,clock_alignment,replay_00,stages_00}.json`）
- 节点日志（未入库，保留在节点）：`/data00/zyq/r39_run_node0_rerun.log`、`/data00/zyq/r39_run_node1_rerun.log`；状态 `/data00/zyq/ep32-r39-status/ep32-fused-subtotal-r39-20261230T0830Z/`（node0/1 exit 0）。

## 判读结论

R39 正确性、时钟对齐与隔离全部通过，融合计数逐轮精确命中推算值，说明“最后一次加法与舍入融合”按设计生效（remote_reduce 核写回/编码等待各降约 1.6/2.8 µs）；但 BS512 Combine clean 仍相对 R38 慢 +2.11 µs、相对目标差 +52.54 µs，BS1/BS32 相比 R37/R38 的首发与 Quiet 均退化约 1–2.4 µs，Dispatch 在 BS1/BS512 也慢 +0.84/+0.58 µs。六项仅 BS512 Dispatch 达标，本轮不通过。

数据局限：BS512 的 25/50/75% 时间与 `roce_supply` 模型假设单卡 25 GB/s、不含报文开销/卡间竞争/真实 SQ 深度，不能单独证明 NIC 断流；融合计数是设备端计数器而非独立校验。

*生成时间：2026-12-30（+08:00）；数据来自 run-id `12300030_q14yo548`。*
