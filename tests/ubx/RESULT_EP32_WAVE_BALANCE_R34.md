# EP32 WAVE BALANCE R34 — 运行结果（agent1）

- 轮次：`agent1/ep32-wave-balance-r34` @ `9d4d360dac865449c6c86a1f54601579280acdb9`
- 协议：`tests/ubx/PROTOCOL_EP32_WAVE_BALANCE_R34.md`
- 运行编号：`ep32-wave-balance-r34-20261230T0405Z`（benchmark-runs `12292024_iuedmdpc`）
- 机器：ubx1（node0）+ ubx2（node1），2×16 Ascend 950，EP32，RDMA（UDMA/HNS_1825），32 rank 合并报告
- 结果归档：`tests/ubx/results/ep32-wave-balance-r34/9d4d360dac865449c6c86a1f54601579280acdb9/udma/ep32-wave-balance-r34-20261230T0405Z/`

## 1. 结论摘要

- 正确性：BS1 / BS32 / BS512 六项算子全部 **passed**（`operator_status={"dispatch":"passed","combine":"passed"}`，`errors={}`，`combine_input=dispatch`），无回退、无错误回传。
- 运行完整性：两机 runner 退出码均 0；`report_ep32_r20.py` 退出 0；384/384 份 `clock_alignment.json` 验收通过（主快照 192 + stages 快照 192）；`admission.csv` 未生成（六项全过，无部分准入）。
- 性能（clean，单位 µs）：

| BS | dispatch | 相对目标 <31.462 / <36.417 / <203.713 | 相对 R33(461c909) | combine | 相对目标 <30.324 / <39.341 / <224.899 | 相对 R33(461c909) | D+C |
|---|---|---|---|---|---|---|---|
| 1 | 39.9801 | FAIL +8.518 | −0.1168 | 52.2411 | FAIL +21.917 | −1.2408 | 92.2212 |
| 32 | 48.1217 | FAIL +11.705 | +0.6487 | 59.4797 | FAIL +20.139 | −0.5421 | 107.6014 |
| 512 | 173.1773 | PASS −30.536 | +0.1510 | 296.3785 | FAIL +71.480 | **−20.3131** | 469.5559 |

- BS512 Dispatch 相对 R32 的 171.073 µs 为 **+2.104 µs**，无新增结论性回退（在 R33/R34 波动 ±0.15 µs 内）；BS512 Combine 相对 R33 隔离基线下降 **20.313 µs（−6.4%）**，是本轮主要收益。
- 受益机制与 wave balance 一致：BS512 combine 四个核组首次 wqe 时刻 `64.73/82.14/124.64/139.69 → 61.09/61.23/61.41/62.58 µs`（后段核组不再晚发 60–78 µs）；末次 wqe 各核组 `224.01/248.03/272.51/288.31 → 254.12/254.10/253.20/253.37 µs`（提前收敛 34 µs 且四组齐平）。RoCE 供给侧 `first_post 49.982→44.555`、`all_active_started 158.719→82.190`、`first_qp_span 108.737→37.636`、`last_qp_span 88.672→22.415`，payload 25/50/75 与末次提交整体前移 11–35 µs；`runs` 从 275.688 增至 337.881、`payload_bytes` 不变（3,144,320），仍净收益 20.3 µs。
- 仍距目标：Combine 三档均未达标（BS512 差距 71.480 µs 最大）；Dispatch BS1/BS32 未达标。

## 2. 环境、构建与启动

- 基线源码：本仓库 `agent1/ep32-wave-balance-r34` @ `9d4d360`；两机各自独立树 `/data00/zyq/ep32-r34-src`，分别重新构建 SHMEM 与 wheel（无共享目录）。
- SHMEM：子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（release/v1.8.0）+ `third-party/patches/shmem-ep16-udma.patch`（SHA256 `2ceea051…ef289`），发布根 `/data00/zyq/ep32-r34-src/third-party/shmem/install/shmem`；两机 `libshmem.so` SHA256 均为 `ad3a94918cd04000b7a5d14a662712fff1148d45c215be38a7761a6a14a78d3a`，与 loaded_rank 映射值一致。
- wheel（`ascend-deepep 0.1.0.dev5`，`pip --isolated --target` 独立安装，未改共享 venv）：
  - node0（ubx1）：`a8881d2305defdd31fa00c9d4f03868e1e6d9da251abd23d2b2a81e1a97fdd28`
  - node1（ubx2）：`3ec008f518cf1e7253a273df211f79e4d536848a57dbdb5264cea67951b714f3`
  - 32/32 `loaded_rank_*.json` 均指向本轮独立目录 `/data00/zyq/ep32-r34-tmp/ep32-wave-balance-r34-20261230T0405Z/node{0,1}/ep32-dc.*/pkg/`，未触碰共享 conda/venv 的 ascend_deepep。
- JIT 头文件 SHA256（32 rank 完全一致，9 份）：
  - `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` `fa2eb7fb…66205`
  - `deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp` `b1415ca2…36852`
  - `deep_ep/include/deep_ep/comm/device_profile.hpp` `7d10d226…f8169`
  - `deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp` `0f3fd7cf…c3815`
  - `csrc/kernels/ep/dispatch.hpp` `098661e7…27a6b`
  - `csrc/ubx/launch.hpp` `9a4aebd6…c3815`
  - `csrc/ubx/kernels/combine_entry.h` `9fa05537…40964`
  - `csrc/ubx/kernels/combine_ep32.h` `1775b475…c252b`
  - `csrc/ubx/kernels/combine_ep32_codec.h` `ed22e2d0…aba12`
- 测试条件：H=4096,E=640,topK=8,BF16,shared,smooth,normal,seed=0,capacity=512；BS 顺序严格 1/32/512；每个 BS 10 轮，clean 与 stages 两套；EP32 cache 库 `libspot_cache_flush.so`（冷 cache + activated refill，按协议设置 `SPOT_CACHE_LIB`）。
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，Python 3.11.18，torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111（`/data00/zyq/ep32-round5-venv`），`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，`HCCL_SOCKET_IFNAME=eth1`，`IBV_EXTEND_DRIVERS`/`IBV_DRIVERS` 指 hrn5-rdmav34 / hrn5（RoCE 设备 HNS_1825）。全新 `MASTER_PORT=34171`、`DEEPEP_SHMEM_ENDPOINT=tcp://<node0>:34172`，两机启动间隔 1 s，全新 JIT（unset `EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`/`DEEPEP_JIT_CACHE_DIR`）。
- 启动链路：两机 staging 脚本 `/data00/zyq/r34_run_node.sh` 先 `tests/ubx/run_ep32_r20.sh --plan 1 32 512`（计划解析 OK：3 个 case，H=4096/E=640/topK=8/BF16/shared，`ep32_stages=true`，cache 库 `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`，protocol `tilexr-graph-wait-table-v1`，tcpstore 主机协同），再正式 `run_ep32_r20.sh 1 32 512`；日志确认 `[EP32] verified wheel JIT headers {…9 份一致…}`、`[LL ST] Python=/data00/zyq/ep32-round5-venv/bin/python; installed package=本轮隔离 pkg`、`EP32 wheel=<node wheel sha> root=<本轮隔离目录> source=9d4d360…`。日志 `/data00/zyq/r34_run_node{0,1}.log`（10605812 B / 10473777 B），退出码 node0=0、node1=0（`R34 runner exit=0`），运行 04:24:26–04:35:14（约 10.5 min）。日志中的 hiroce5 version warning / libmlx5 加载告警与本进程退出期 `ElasticBuffer.__del__` ignored exception 为已知噪声（与 R33 相同），不影响结果与退出码。

## 3. 正确性、时钟与证据完整性

- `case_00000/00001/00002/normal/result.json`：BS1/BS32/BS512 全部 `operator_status={'dispatch':'passed','combine':'passed'}`、`errors={}`、`combine_input='dispatch'`。
- 负向对照：本轮未配置 `EP32_COMBINE_EXCHANGE_FOR_TEST` 等负向注入（协议默认不启用），不适用；报告脚本完整性检查（iter 10、rapid 5、每 rank 证据、数据存在、`clock_sync_aligned` 全真）全部通过。
- 时钟：`clock_alignment.json` 共 384 份（主快照 192 份 = 3 BS × 2 op × 32 rank，stages 快照 192 份），**384/384 accepted**（`records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10, accepted=true`），无 warning/error。`environment.json` 中 `clock_alignment.files/accepted=192` 为主快照口径；stages 快照另行核对 192/192 通过。
- 报告解析：`python tests/ubx/report_ep32_r20.py /data00/zyq/r34-merged/12292024_iuedmdpc --summary-csv r34_summary.csv` 退出 0，无 warning；`admission.csv` 不生成（六点均通过正确性）。

## 4. Dispatch 证据（stages 详细数据取后五轮 5–9）

- BS1：`route_first_post 4.596`、`paired_seen 26.254`、`paired_route_seen 20.079`、`prepack_end 6.855`、`stripe_ready 7.610`、`last_rdma_post 10.589`、`pair_count_forward 25.419`、`receive_count_end 29.837`、`receive_buffers_ready 35.605`、`rx_last_output 38.431`、`end 39.114` µs。
- BS32：`route_first_post 4.724`、`paired_seen 30.871`、`prepack_end 7.332`、`stripe_ready 8.082`、`last_rdma_post 11.366`、`pair_count_forward 25.433`、`receive_count_end 29.609`、`receive_buffers_ready 37.249`、`rx_last_output 44.938`、`end 46.176` µs。
- BS512：量化 `quantized_rows=512`、`active_qps=8`、`local_route_bytes=0`；三段 RDMA 提交 `rdma_phase0/1/2 = 15.066/17.644/19.572`（R33 `15.033/17.544/19.482`，基本持平）；`route_first_post 10.287`、`paired_seen 37.938`、`paired_route_seen 32.676`、`prepack_end 17.367`、`stripe_ready 13.345`、`last_rdma_post 19.584`；到达/收齐：`paired_first_arrive 33.929`、`paired_last_arrive 138.150`、`receive_buffers_ready 72.216`、`pair_count_forward 37.922`、`receive_count_end 41.480`、`rx_last_output 166.280`、`end 179.408` µs（R33：33.625/138.361/72.577/38.144/41.814/166.224/179.195，折叠与对端路径无实质变化）。
- `fold_issue_max_us` 均值/最大：BS1 `1.103 / 1.381`（R33 1.030 / —）、BS32 `1.048 / 1.274`、BS512 `0.782 / 1.315`（R33 0.790）；`local_route_bytes` BS1 704、BS32 6656、BS512 0。

## 5. Combine 证据

- 全部 480 行（3 BS × 32 rank × 5 轮）`route_exchanges=0`、`helper_rows=0`、`posted_helper_rows=0`、`early_rows=0`，无返回包/helper 回传，未观测到超额回传。
- 各 BS tail（µs，均值 / 最慢 rank-iter end）：

| BS | first_return | last_return | last_observed | last_quiet | final_last | output_done | subtotal_post0 | subtotal_post7 | end（均值 / 最大 @rank,it,role） |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 30.258 | 30.266 | 43.580 | 52.577 | 44.927 | 45.261 | 30.607 | — | 52.757 / 58.506 @r21,it6,remote_reduce |
| 32 | 23.713 | 33.893 | 52.208 | 58.867 | 52.949 | 53.027 | 33.976 | — | 59.074 / 64.026 @r11,it6,remote_reduce |
| 512 | 44.979 | 264.808 | 288.727 | 301.695 | 297.623 | 298.059 | 93.347 | 264.856 | 302.019 / 314.787 @r0,it6,remote_reduce |

- BS512 对照 R33（隔离基线同报告脚本重算）：`first_return 51.060→44.979`、`last_return 299.796→264.808`（−34.99）、`last_observed 314.779→288.727`（−26.05）、`last_quiet 324.474→301.695`（−22.78）、`output_done 315.705→298.059`、`subtotal_post0 162.343→93.347`（−68.99）、`subtotal_post7 299.804→264.856`（−34.95）；`last_return→last_observed` 拖尾 14.98→23.92 µs（绝对收窄，占比变大是末次提交提前的结果），`last_observed→last_quiet` 9.70→12.97 µs；最慢 rank-iter end 337.377→314.787 µs。
- BS512 每核组（cores 0-7/8-15/16-23/24-31，各 1280 行）：

| 指标 | 组 | R34 | R33 隔离 |
|---|---|---|---|
| 首次 wqe (µs) | 0-7 / 8-15 / 16-23 / 24-31 | 61.09 / 61.23 / 61.41 / 62.58 | 64.73 / 82.14 / 124.64 / 139.69 |
| 末次 wqe (µs) | 0-7 / 8-15 / 16-23 / 24-31 | 254.12 / 254.10 / 253.20 / 253.37 | 224.01 / 248.03 / 272.51 / 288.31 |
| final_poll_ticks_us | 0-7 / 8-15 / 16-23 / 24-31 | 2.93 / 2.89 / 2.92 / 2.99 | 10.53 / 7.75 / 2.40 / 0.01 |
| window_probes | 0-7 / 8-15 / 16-23 / 24-31 | 36.99 / 37.62 / 38.05 / 37.78 | 31.08 / 43.05 / 52.75 / 58.14 |
| member_poll_ticks_us | 0-7 / 8-15 / 16-23 / 24-31 | 66.19 / 66.64 / 65.81 / 65.23 | 54.40 / 66.62 / 81.16 / 90.80 |

  结论：R33 中 16-31 组首发显著偏晚（+60~75 µs）且末次提交偏晚 +24~64 µs；R34 将四组首发对齐在 61–63 µs、末次提交对齐在 ~253–254 µs，各核组轮询量均衡（36.99–38.05）。接收端拖尾（last_return→last_observed）是当前 BS512 剩余的主要组成（~24 µs），但未因均衡而变差绝对值。

## 6. RoCE 供给 BS512（后五轮 160 卡次，clipped_runs=0 全部可用）

| 指标（µs 除注明） | R34 均值 | R33 隔离重算均值 | 差 |
|---|---|---|---|
| active_qps | 32 | 32 | 0 |
| first_post | 44.555 | 49.982 | −5.427 |
| all_active_started | 82.190 | 158.719 | −76.529 |
| first_qp_span | 37.636 | 108.737 | −71.101 |
| last_qp_span | 22.415 | 88.672 | −66.257 |
| payload25_post | 108.034 | 137.834 | −29.800 |
| payload50_post | 176.783 | 189.223 | −12.440 |
| payload75_post | 225.862 | 232.165 | −6.303 |
| last_post | 264.554 | 299.534 | −34.980 |
| max_card_post_gap | 7.095 | 9.738 | −2.643 |
| runs（计数） | 337.881 | 275.688 | +62.193 |
| payload_bytes | 3,144,320 | 3,144,320 | 0 |
| model_service | 125.773 | 125.773 | 0 |
| model_idle | 95.351 | 124.113 | −28.762 |
| model_max_idle | 6.642 | 9.346 | −2.704 |
| idle_overlap_next_prep | 13.225 | 22.158 | −8.933 |
| idle_overlap_next_issue | 79.890 | 96.175 | −16.285 |

- 说明：R33 基线由本轮 `tests/ubx/report_ep32_r20.py` 在 R33 归档**副本**（`/data00/zyq/r34-recompute-r33/12291917_eo_kq6mg`）离线重算，原始归档未改动。
- 对照协议给出的 R33（1855Z）手算口径（first 49.40 / all_active 158.29 / span 108.89/89.39 / 25-50-75 137.50/188.91/231.73 / last 299.32 / gap 9.44）：重算均值与之逐项一致（软件表 49.982/158.719/108.737/88.672/137.834/189.223/232.165/299.534/9.738），口径可用。
- 解释：批次增多 62 批（337.9 vs 275.7，均由末波/半波更细的聚发产生）并未抵消收益；`payload_bytes` 不变、`last_post` 仍提前 35.0 µs，`first_post`→`last_post` 窗口从 249.6 缩至 220.0 µs；`model_idle` 与 `model_max_idle` 同步下降，说明所有 QP 更早启动有效收窄空闲窗，而不是靠加批发量。

## 7. 相对 R32 与 R33 的对照结论

- R34 vs R33 隔离（461c909，同一套 R34 报告脚本重算）：

| BS | dispatch | combine |
|---|---|---|
| 1 | 39.9801 vs 40.0969（−0.1168） | 52.2411 vs 53.4819（−1.2408） |
| 32 | 48.1217 vs 47.4730（+0.6487） | 59.4797 vs 60.0218（−0.5421） |
| 512 | 173.1773 vs 173.0264（+0.1510） | 296.3785 vs 316.6916（**−20.3131**） |

- BS512 dispatch 173.177 µs 相对 R32 171.073 µs 为 +2.104 µs（幅度接近本轮噪声，未构成与 R34 改动相关的回退）；combine 相对 R32 366.541 µs 累计 −70.162 µs。
- 与目标的距离：dispatch BS1 +8.52、BS32 +11.70（BS512 已达标 −30.54）；combine BS1 +21.92、BS32 +20.14、BS512 +71.48。本轮改善集中在 BS512 供给/均衡，未改变小 BS 的 receive 尾包与末波小计路径，下一步应继续压缩 last_return→last_observed 的接收拖尾和 BS512 末波（post7 264.86 µs）。

## 8. 归档与推送

- 结果分支：`agent1/ep32-wave-balance-r34-results`（新分支）；报告位于 `tests/ubx/RESULT_EP32_WAVE_BALANCE_R34.md`；数据位于 `tests/ubx/results/ep32-wave-balance-r34/9d4d360dac865449c6c86a1f54601579280acdb9/udma/ep32-wave-balance-r34-20261230T0405Z/`。
- 归档内容：`cases.json`、`summary.json`、`summary.csv`、`ranks.csv`、`r34_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`case_*/normal/{result,dispatch_result,combine_result}.json`、`environment.json`、`analysis_r34.txt`、`r33_baseline_461c909_summary.csv`、`r33_baseline_461c909_roce_supply_bs512.csv`、`evidence_ranks.tar.gz`（1088 成员：32 loaded_rank + 96 progress jsonl + 各 rank cache/clock_alignment/stages 快照）。
- 未包含 `admission.csv`（无部分通过项）；stages 详细数据全部解析成功，未触发阶段解析失败回退。
- 环境与原始运行日志留在 ubx1 `/data00/zyq/r34_run_node0.log`、ubx2 `/data00/zyq/r34_run_node1.log`；合并结果 `/data00/zyq/r34-merged/12292024_iuedmdpc`（ubx1）。
