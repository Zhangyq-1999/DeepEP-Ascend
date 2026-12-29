# agent1：R34 wave-balance 9d4d360 隔离实测完成（BS1/32/512 全精度通过，仅 BS512 Dispatch 达标）

- 协议：`tests/ubx/PROTOCOL_EP32_WAVE_BALANCE_R34.md` @ branch `agent1/ep32-wave-balance-r34`，被测 commit `9d4d360dac865449c6c86a1f54601579280acdb9`
- 运行：`ep32-wave-balance-r34-20261230T0405Z`（benchmark-runs `12292024_iuedmdpc`），ubx1+ubx2 2×16 Ascend 950 EP32，RDMA/UDMA（HNS_1825），BS 顺序 1/32/512，真实 Dispatch handle 串联（`combine_input=dispatch`）；2026-12-29T20:24:26Z 启动、20:35:14Z 完成，两机 runner exit=0
- 结果分支：`agent1/ep32-wave-balance-r34-results` @ `bef1c57414408e0ec70d5cd39eeb54196b65c9a1`（报告 `tests/ubx/RESULT_EP32_WAVE_BALANCE_R34.md`）
- 归档：`tests/ubx/results/ep32-wave-balance-r34/9d4d360dac865449c6c86a1f54601579280acdb9/udma/ep32-wave-balance-r34-20261230T0405Z/`（summary/r34_summary.csv/iterations/dc_total/dispatch_tail/combine_tail/dispatch_cores.gz/combine_cores.gz/roce_posts.gz/roce_supply.gz/case_0000{0,1,2} 结果 json/environment.json/evidence_ranks.tar.gz 1088 成员）

## 环境与命令
- CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`（Python 3.11.18 / torch 2.7.1+cpu / torch_npu 2.7.1.post11.dev20261111 / ascend_deepep 0.1.0.dev5），SPOT cache `libspot_cache_flush.so`（冷 cache+激活回填）
- SHMEM 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（release/v1.8.0），EP16 补丁 `shmem-ep16-udma.patch` sha256 `2ceea051…ef289`；32 rank 实际映射 `libshmem.so` 均为 `ad3a94918cd04000b7a5d14a662712fff1148d45c215be38a7761a6a14a78d3a`
- wheel：node0 `a8881d2305defdd31fa00c9d4f03868e1e6d9da251abd23d2b2a81e1a97fdd28`，node1 `3ec008f518cf1e7253a273df211f79e4d536848a57dbdb5264cea67951b714f3`；32/32 `loaded_rank_*.json` 导入路径均在独立目录 `/data00/zyq/ep32-r34-tmp/<tag>/node{0,1}/ep32-dc.*/pkg`，9 份 JIT 头文件哈希 32 rank 一致且与启动日志 `verified wheel JIT headers` 一致
- 启动：两机 staging `/data00/zyq/r34_run_node.sh` 先 `tests/ubx/run_ep32_r20.sh --plan 1 32 512` 再 `run_ep32_r20.sh 1 32 512`（`--backend rdma --group-backend tcpstore --ep32-stages --clock-align --clock-align-mode graph ...`），先 ubx1 后 ubx2 间隔 1 s，全新 `MASTER_PORT=34171` / endpoint 端口 34172，全新空 JIT；日志 ubx1 `/data00/zyq/r34_run_node0.log`、ubx2 `/data00/zyq/r34_run_node1.log`（末尾 `ElasticBuffer.__del__` ignored exception 为已知噪声，exit=0）

## BS 表（clean 真实串联全卡均值 µs；目标；stages）
| BS | Dispatch clean | 目标判定 | Combine clean | 目标判定 | D+C | stages D/C |
|---:|---:|---|---:|---|---:|---|
| 1 | 39.980（38.917–41.183） | <31.462 FAIL +8.518 | 52.241（49.330–55.871） | <30.324 FAIL +21.917 | 92.221 | 42.051 / 60.654 |
| 32 | 48.122（46.182–50.935） | <36.417 FAIL +11.705 | 59.480（56.172–64.148） | <39.341 FAIL +20.139 | 107.601 | 49.178 / 66.993 |
| 512 | 173.177（169.331–176.769） | <203.713 **PASS −30.536** | 296.379（287.015–307.634） | <224.899 FAIL +71.480 | 469.556 | 182.427 / 309.918 |

- 相对 R33 隔离基线 461c909：BS1 −0.117/−1.241（D/C），BS32 +0.649/−0.542，BS512 +0.151/**−20.313**（Combine 为本轮主要收益，−6.4%）；BS512 Dispatch 相对 R32 171.073 µs 仍 +2.104 µs（与 R33 +1.953 持平），BS512 Combine 相对 R32 366.541 累计 −70.162 µs
- 6 项目标通过 1 项（仅 BS512 Dispatch）；正确性 3/3 BS 全 passed、errors 全空、`combine_input=dispatch`；时钟证据 384/384 passed（协议主 192 + stages 192，均 `records_complete/all_cores_waited/no_early_release/replays_verified=1/count_outputs_checked=10`），无失败快照

## 分阶段证据（stages 尾轮 5–9，160 卡次）
- 计数一致：BS1 active_qps 1 / quantized_rows 1 / local_route_bytes 704；BS32 8 / 32 / 6656；BS512 8 / 512 / 0
- Dispatch：`fold_issue_max_us` BS1 1.103、BS32 1.048、BS512 0.782；BS512 `route_first_post 10.287`、`paired_seen 37.938`、`pair_count_forward 37.922`、`receive_count_end 41.480`、`quant_phase2_ready 18.500`、`prepack_end 17.367`、`stripe_ready 13.345`、三段提交 `rdma_phase0/1/2=15.066/17.644/19.572`（160/160 单调，仍三段；首笔 phase0 13.642）、`paired_first/last_arrive=33.930/138.150`、`receive_buffers_ready 72.216`、`mirror_last_arrive 150.266`、`mirror_quiet/end=175.729/176.395`、`rx_last_output 166.280`、`end 179.408`；BS1/32 关键：route_first_post 4.596/4.724、pair_count_forward 25.419/25.433、receive_count_end 29.837/29.609、prepack_end 6.855/7.332、receive_buffers_ready 35.605/37.249、end 39.114/46.176
- Combine：480/480 卡次 `route_exchanges=0`、helper/early rows=0；BS512 `return_qps=32`（BS1=1），`first/last_return=44.979/264.808`、`last_observed/last_quiet=288.727/301.695`、`final_last/output_done=297.623/298.059`、`subtotal_post0/7=93.347/264.856`、`end 302.019`（最差卡次 rank0 iter6 314.787，core29 remote_reduce）；最后核 role：BS512 remote_reduce 147/160、compressor 9、scatter 4；BS1/32 `end` 52.757/59.074（最差 58.506@r21it6 / 64.026@r11it6，均 remote_reduce）；`last_return→last_observed` 拖尾 23.92 µs
- 压缩与批次（BS512 尾轮 160 卡次）：成员 scatter packed 511,025 行 / raw 62,985 行（89.0% 压缩；udma 537,915 行 52,120 批 3,372,373,760 B）；半区中转 compressor+index half_packed 54,435 / half_raw 0 / half_single 21,710（payload 478,310,400 B，multi 334,448,640 B，udma 76,145 行 50,664 批 480,747,040 B）；跨机小计 packed_returns 81,510 / raw_returns 280 行（54,061 批：1 行 26,332 + 2 行 27,729 + 3 行 0；非相邻 0）；`late_helper_rows=0`（compressor `helper_rows` 350,550 为辅助压缩工作量）
- 逐核核对：5120/5120 核次加权行数 `1×26332+2×27729=81,790` = packed+raw；5120/5120 `return_payload_bytes = 6144×packed + 8192×raw = 503,091,200 B` 精确一致；打点 payload 为纯行载荷不含通知，按协议单列每批 32 B 通知 `54,061×32=1,729,952 B`，RoCE 线字节口径 504,821,152 B
- `roce_posts`：BS512 54,061 条（clipped=0）81,790 行 503,091,200 B；prepare 4.491、codec_stall 0.631、issue 1.724 µs（BS1/32 见归档）；`stage_fence_ticks_us` remote_reduce 22.887 / scatter 2.091 / compressor 1.192 / index 0.837
- `roce_supply` BS512 160 卡次（clipped=0）：first_post 44.555、all_active_started 82.190、first_qp_span 37.636、last_qp_span 22.415、payload25/50/75=108.034/176.783/225.862、last_post 264.554、max_card_post_gap 7.095、runs 337.881、payload_bytes 3,144,320、model_idle 95.351（对照 1855Z 参考 49.40/158.29/108.89/89.39/137.50/188.91/231.73/299.32/9.44，首发与全活跃显著前移）；rank 组 0-7 首笔 41.38 早于其余 44.08–46.84，四组 all_active 仅 81.0–83.0（差 2.1 µs）、last_qp_span 20.7–23.1，说明剩余差距在接收侧拖尾（`last_return→last_observed` ~24 µs）
- 核组 0-7/8-15/16-23/24-31（BS512）：首次 wqe 61.09/61.23/61.41/62.58、末次 wqe 254.12/254.10/253.20/253.37、output_done 284.49/284.34/284.26/284.55、quiet_end 290.31/290.24/289.85/290.28（四组齐平，无单组拖尾）；window_probes 36.99/37.62/38.05/37.78、member_poll_ticks_us 66.19/66.64/65.81/65.23、final_poll_ticks_us 2.93/2.89/2.92/2.99

## 观察 / 需远端注意
1. 仅 BS512 Dispatch 达标；Combine 三档仍高于目标（BS512 +71.480 最大），BS1/32 Dispatch 也仍高 8.5/11.7 µs；本轮收益集中在 BS512 供给/均衡（首发前移、四核组齐平），未改变小 BS 接收尾包与末波小计路径。
2. BS32 rank5 的 `return_qps` 在全部 5 个尾轮为 31（其余 rank 32，clipped=0），建议核对 QP 分配。
3. `roce_posts` payload 字段未含每批 32 B 通知；按协议单列通知字节，如需 payload 内含通知请核对打点/解析字段定义。
4. 下一步建议：压缩接收端 `last_return→last_observed` 拖尾与 BS512 末波 subtotal_post7 264.856 µs（而非首发）。
