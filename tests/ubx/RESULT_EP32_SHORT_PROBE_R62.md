# RESULT EP32 R62 — short probe receive bitmap + raw-frame tag

- 协议: `agent1/ep32-short-probe-r62` (编号 R62, [PROTOCOL_EP32_SHORT_PROBE_R62.md](PROTOCOL_EP32_SHORT_PROBE_R62.md))
- Agent: agent1
- 仓库: `Zhangyq-1999/DeepEP-Ascend`
- 基准: `ep32-short-probe-r62-20261231T0721Z` (`880d8560c91b1b1f3b020fe9b0d223944f2fdc52`)
- 父提交: `7633593a73303d8f0edfd17d002ed160b6dc7c78` (`agent1/ep32-relay-first-r61`，R62 在其上含两笔补丁)
- 参考基线: `ep32-relay-first-r61-20261231T0435Z` (7633593a), `ep32-inline-fold-r58-20261231T0100Z`
- 运行: ubx1+ubx2 各 8×Ascend 950 / EP16，共 32 卡，容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 原始数据: `tests/ubx/results/ep32-short-probe-r62/ep32-short-probe-r62-20261231T0721Z/`
- run_id: `12302330_p5na2xxw`; 测试时间 2026-12-31 07:29:04–07:40:07 (+08:00)
- 配置: H4096/E640/K8/bf16/shared scale/int32/seed0/normal，BS=[1,32,512]，warmup=5/iters=10/tail=5，clock-align graph，clean + stages，combine_input=dispatch，路由等待每算子每点 10/10 验证，四源 fold 3×32×10 replay 验证
- 环境: CANN 9.2.T101；独立 wheel 每机各构建与安装于隔离目录 `ep32-r62-tmp/<tag>/node{0,1}`（node0 `a60a88e2…`、node1 `b99013e9…`）；两机独立构建的 `libshmem.so` 一致 `7d9da9de…`（patch sha `2ceea051…`，子模块 `b41a8fa5`）；JIT/启动头文件 9 项哈希 32 卡一致并与 summary 中记录一致；SPOT cache 库 sha `3f328b3f…`
- 正确性: 3/3 点 PASS（dispatch / combine 均 passed，无错误）；时钟对齐 384/384 aligned，replay 384/384，stages 192/192
- 自动检查: `checks_r62.txt` **139/139 OK**

## 1. 验收结果（clean，µs）
| BS | 算子 | clean | fastest | slowest | spread | target | margin | 判定 | vs R61 | vs R58 | stages |
|---|---|---|---|---|---|---|---|---|---|---|---|
| BS1 | dispatch | 32.1099 | 31.0352 | 33.3784 | 2.3432 | 31.462 | +0.6479 | FAIL | -0.0760 | -0.1618 | 34.5579 |
| BS1 | combine | 33.9495 | 31.2254 | 35.7490 | 4.5236 | 30.324 | +3.6255 | FAIL | -0.1803 | +0.6192 | 40.9267 |
| BS32 | dispatch | 40.5015 | 39.8422 | 41.2924 | 1.4502 | 36.417 | +4.0845 | FAIL | +0.8210 | +0.7566 | 42.4211 |
| BS32 | combine | 43.6099 | 42.7190 | 44.3096 | 1.5906 | 39.341 | +4.2689 | FAIL | -0.5676 | +0.4802 | 50.4971 |
| BS512 | dispatch | 172.6348 | 169.0452 | 177.7980 | 8.7528 | 203.713 | -31.0782 | PASS | -0.3590 | -0.0143 | 181.1424 |
| BS512 | combine | 193.7801 | 190.1756 | 197.7734 | 7.5978 | 200.000 | -6.2199 | PASS | -0.3795 | +0.5001 | 204.8693 |

- 通过 target 的只有 BS512 dispatch / combine（2/6）；BS1/BS32 仍未达标，BS32 距离最大（dispatch +4.08 / combine +4.27 µs）。
- BS512 dispatch 172.6348 µs，相对 R32 基线 171.073 慢 +1.5618 µs（+0.91%）；BS512 combine 193.7801 µs（target 余量 -6.22 µs）。
- 相对 R61：BS1 D -0.0760 / C -0.1803，BS32 D +0.8210 / C -0.5676，BS512 D -0.3590 / C -0.3795；相对 R58：BS1 D -0.1618 / C +0.6192，BS32 D +0.7566 / C +0.4802，BS512 D -0.0143 / C +0.5001。R62 两笔补丁总体是小幅互有胜负，未改变达标格局。

## 2. D+C 连跑（真实链式，clean，µs）
| BS | dispatch | combine | dc | fastest | slowest | target | margin |
|---|---|---|---|---|---|---|---|
| BS1 | 32.1099 | 33.9495 | 66.0594 | 62.3104 | 68.5222 | 61.786 | +4.2734 |
| BS32 | 40.5015 | 43.6099 | 84.1114 | 83.0844 | 85.1524 | 75.758 | +8.3534 |
| BS512 | 172.6348 | 193.7801 | 366.4149 | 361.0786 | 372.5720 | 403.713 | -37.2981 |

## 3. 逐轮每卡接收核时间线（dispatch）
每 BS 160 个 (rank, iteration) 卡-轮，取该卡接收核（`receive_tasks>0`）中的最晚值后再统计；完整 480 行见 `dispatch_receive_timeline.csv`。

### BS1

- 接收任务几何: 160/160 卡-轮满足每轮接收任务总数 = 8×BS = 8；
  - BS1: core 33–40 每核 1 行（8 核 × 1 = 8）。
- 最晚核角色分布: receive 157/expand 3（160 卡-轮）

| 指标 (µs) | 统计 |
|---|---|
| 接收核最晚 Count 结束 | mean 3.7056 / min 2.6710 / max 4.9570 (r0,i7) |
| 任务建立 tasks_built | mean 27.4639 / min 25.0670 / max 30.8900 (r24,i8) |
| 首批到达 first_packet_ready | mean 28.8921 / min 26.6370 / max 31.7780 (r24,i8) |
| 末次到达 rx_last_ready | mean 28.8921 / min 26.6370 / max 31.7780 (r24,i8) |
| 最后输出 rx_last_output | mean 30.7440 / min 28.5340 / max 33.8410 (r24,i8) |
| 尾表 max_task_build | mean 0.7425 / min 0.2930 / max 1.4710 (r22,i9) |
| 尾表 count_to_tasks_max | mean 24.6121 / min 21.9490 / max 27.8850 (r16,i5) |
| 尾表 ready_to_scan_max | mean 1.3696 / min 0.6550 / max 1.9100 (r26,i8) |
| 扇出核结束 | mean 24.7399 / min 23.0210 / max 27.3800 (r31,i8) |
| 该卡 end | mean 31.6374 / min 29.1470 / max 34.9210 (r24,i8) |

- 接收核累计轮询/消费（对 `receive_tasks>0` 接收核求和，单位 µs，非墙钟可加值，仅作相对比较）: poll sum mean 6.9155 / min 4.8230 / max 13.6540 (r19,i8)，consume sum mean 17.0481 / min 12.3450 / max 19.1470 (r8,i8)；R61 同口径 poll/consume 为 5.9101 / 18.4605。

### BS32

- 接收任务几何: 160/160 卡-轮满足每轮接收任务总数 = 8×BS = 256；
  - BS32: core 28–55 共 28 核（28–32、33–36 为 10 行，其余 9 行，合计 256）。
- 最晚核角色分布: receive 129/expand 31（160 卡-轮）

| 指标 (µs) | 统计 |
|---|---|
| 接收核最晚 Count 结束 | mean 24.4970 / min 23.2770 / max 26.1670 (r15,i7) |
| 任务建立 tasks_built | mean 28.7177 / min 27.0440 / max 31.1740 (r12,i8) |
| 首批到达 first_packet_ready | mean 30.4143 / min 28.8270 / max 32.9190 (r12,i8) |
| 末次到达 rx_last_ready | mean 38.0539 / min 36.4560 / max 41.0160 (r10,i7) |
| 最后输出 rx_last_output | mean 38.7419 / min 37.1240 / max 41.6790 (r10,i7) |
| 尾表 max_task_build | mean 1.4032 / min 0.8230 / max 1.9890 (r22,i7) |
| 尾表 count_to_tasks_max | mean 25.3928 / min 23.7780 / max 27.8140 (r12,i8) |
| 尾表 ready_to_scan_max | mean 1.3939 / min 0.7470 / max 1.8900 (r1,i6) |
| 扇出核结束 | mean 31.3059 / min 29.2790 / max 33.4910 (r31,i9) |
| 该卡 end | mean 39.5093 / min 37.7420 / max 42.3410 (r10,i7) |

- 接收核累计轮询/消费（对 `receive_tasks>0` 接收核求和，单位 µs，非墙钟可加值，仅作相对比较）: poll sum mean 72.1989 / min 51.4870 / max 101.7440 (r28,i8)，consume sum mean 141.4681 / min 125.5320 / max 154.6870 (r0,i5)；R61 同口径 poll/consume 为 58.8746 / 139.5084。

### BS512

- 接收任务几何: 160/160 卡-轮满足每轮接收任务总数 = 8×BS = 4096；
  - BS512: core 28–55 共 28 核（28–35 为 147 行，其余 146 行，合计 4096）。
- 最晚核角色分布: stripe 107/expand 53（160 卡-轮）

| 指标 (µs) | 统计 |
|---|---|
| 接收核最晚 Count 结束 | mean 34.2311 / min 31.8880 / max 40.6920 (r31,i7) |
| 任务建立 tasks_built | mean 38.7742 / min 36.4170 / max 45.0430 (r31,i7) |
| 首批到达 first_packet_ready | mean 46.4191 / min 42.6110 / max 54.6680 (r31,i7) |
| 末次到达 rx_last_ready | mean 165.1145 / min 159.2750 / max 171.2800 (r18,i7) |
| 最后输出 rx_last_output | mean 166.7853 / min 163.0990 / max 173.5100 (r7,i6) |
| 尾表 max_task_build | mean 1.9594 / min 1.2710 / max 2.3480 (r15,i6) |
| 尾表 count_to_tasks_max | mean 23.9011 / min 21.4080 / max 30.1480 (r31,i7) |
| 尾表 ready_to_scan_max | mean 1.4356 / min 0.6880 / max 2.0380 (r5,i8) |
| 扇出核结束 | n/a（BS512 无 direct/prefix fanout 结束列） |
| 该卡 end | mean 178.1530 / min 173.1090 / max 184.6480 (r4,i8) |

- 接收核累计轮询/消费（对 `receive_tasks>0` 接收核求和，单位 µs，非墙钟可加值，仅作相对比较）: poll sum mean 1768.0426 / min 1608.8330 / max 1855.2450 (r3,i6)，consume sum mean 1603.8342 / min 1575.2560 / max 1627.2380 (r10,i5)；R61 同口径 poll/consume 为 1835.8080 / 1480.7247。
- BS512 三阶段 RDMA post 存在性 160/160；`paired_first_arrive_us` mean 32.6913、`paired_last_arrive_us` mean 137.3173（尾表）。

观察：
- 首批/末批间开销主要体现在 BS32（poll 72.20 / consume 141.47）与 BS512（poll 1768.04 / consume 1603.83）；BS1 仅 8 个单行任务，poll 6.92 / consume 17.05。相比 R61 同口径，BS1 poll +1.01 / consume -1.41，BS32 poll +13.32 / consume +1.96，BS512 poll -67.77 / consume +123.11（R61 基线见 `analysis_r62.txt` 末段）。BS1/BS32 的 clean 未因固定宽度接收位图明显受益（BS32 D +0.82 µs），BS512 略降 0.36 µs。
- BS1/BS32 最后的 `last_core` 仍是接收核为主（BS1 receive 157/160、BS32 receive 129/160 + expand 31/160），BS512 则以 stripe 107/160 与 expand 53/160 收尾（`last_core_role` 分布由 `dispatch_tail.csv` 统计）。

## 4. Combine 发端/收端配对分析（rank XOR 16，同轮次）
`roce_posts.csv.post_us` 取发端首/末次 post；`combine_tail.csv.last_return_us` 是发端本地时间；收端观测取同一卡-轮新增的 `paired_last_observed_us` 与 `paired_output_done_us`。480/480 卡-轮的 `paired_rank == rank^16`，且 `paired_last_observed_us` / `paired_output_done_us` 与对端 `last_observed_us` / `output_done_us` 逐项一致（0 缺项）；`last_return_us < paired_last_observed_us` 480/480，未用发端时间填补。

| BS | 发端首次 post | 发端末次 post | 发端 last_return(本地) | 收端 paired_last_observed | 收端 paired_output_done | 末次 post→收端观测 | 发端 last_return→收端观测 | 观测→输出 |
|---|---|---|---|---|---|---|---|---|
| BS1 | 18.1219 | 18.1219 | 18.4846 | 31.6492 | 33.2150 | 13.5273 | 13.1646 | 1.5658 |
| BS32 | 19.1285 | 23.1747 | 23.3117 | 41.3266 | 42.2885 | 18.1519 | 18.0149 | 0.9619 |
| BS512 | 29.6705 | 142.6456 | 142.7395 | 193.5095 | 194.5477 | 50.8639 | 50.7701 | 1.0381 |

- 负值计数：末次 post→收端观测 0/480，发端 last_return→收端观测 0/480，即本批数据中发端提交/返回均早于对端观测，未出现提交或观测倒挂。
- 以 BS32 为例：发端首次 post 19.1285、末次 post 23.1747、发端本地 last_return 23.3117；收端 `paired_last_observed_us` 41.3266、`paired_output_done_us` 42.2885。发端末次提交到对端观测的 18.0149 µs（last_return 口径）包含对端轮询/调度/接收路径，不能解释为纯网络时延；观测到输出的 0.9619 µs 为收端本地归约/输出路径。
- BS1: 观测→输出 1.5658 µs；BS512: 发端末次 post 142.6456→收端观测 193.5095 的 50.7701 µs 含长尾供给与对端接收进度，收端观测→输出 1.0381 µs。

## 5. Combine 短列表探测 / 等待 / 提交 / 输出：R58 vs R61 vs R62（clean，µs；stages 单列）

### BS1
| 版本 | clean | stages | short_polls | short_inputs | 首探 | 等待半区 short_half_ready | 等待成员 ready short_owner_ready | w0 half misses | w0 relay member misses | w0 owner member misses | member poll max | 首提交(本地) | 末提交(远端) | 首次返回 | 末次返回 | 收端观测 | 收端输出 | 收尾核输出 | end |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| R58 | 33.3303 | 41.6129 | 5.3250 | 11.1125 | 6.0628 | 14.1141 | 14.2284 | 0.0000 | 0.0000 | 0.0000 | 1.7989 | 6.8574 | 6.9442 | 19.2930 | 19.3016 | 32.5868 | 33.8874 | 33.8874 | 34.0385 |
| R61 | 34.1298 | 40.5430 | 5.9625 | 12.3875 | 6.3933 | 13.9176 | 14.0386 | 0.0000 | 0.0000 | 0.0000 | 2.3345 | 6.4287 | 6.5696 | 18.6313 | 18.6398 | 31.7585 | 32.8175 | 32.8175 | 32.9724 |
| R62 | 33.9495 | 40.9267 | 5.4000 | 11.6000 | 5.9628 | 13.8361 | 13.9419 | 0.0000 | 0.0000 | 0.0000 | 2.2061 | 6.4501 | 6.5193 | 18.4760 | 18.4846 | 31.6492 | 33.2150 | 33.2150 | 33.3676 |

### BS32
| 版本 | clean | stages | short_polls | short_inputs | 首探 | 等待半区 short_half_ready | 等待成员 ready short_owner_ready | w0 half misses | w0 relay member misses | w0 owner member misses | member poll max | 首提交(本地) | 末提交(远端) | 首次返回 | 末次返回 | 收端观测 | 收端输出 | 收尾核输出 | end |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| R58 | 43.1297 | 50.5441 | 261.2688 | 546.6187 | 5.9043 | 15.4649 | 14.4792 | 0.0000 | 0.0000 | 0.0000 | 6.9942 | 7.5490 | 8.5364 | 19.7605 | 23.4626 | 41.4962 | 42.5552 | 42.5427 | 42.7676 |
| R61 | 44.1775 | 51.2493 | 255.6438 | 507.9187 | 6.7278 | 16.1621 | 15.1304 | 0.0000 | 0.0000 | 0.0000 | 8.2188 | 7.8508 | 8.6942 | 20.2914 | 24.0400 | 42.1865 | 43.0793 | 43.0711 | 43.4307 |
| R62 | 43.6099 | 50.4971 | 249.3250 | 508.5688 | 6.0622 | 15.3334 | 14.2792 | 0.0000 | 0.0000 | 0.0000 | 7.2014 | 7.4482 | 8.4231 | 19.5194 | 23.3117 | 41.3266 | 42.2885 | 42.2691 | 42.5824 |

R62 BS1: short_polls 5.40（R58 5.325 / R61 5.9625），short_inputs 11.60（R58 11.1125 / R61 12.3875）；BS32: 249.325 / 508.5688（R58 261.2688 / 546.6187，R61 255.6438 / 507.9187），探测次数与请求槽数量级保持一致，没有探测膨胀。BS1/BS32 的 w0 half/relay/owner misses 均为 0（三版本均 0），等待半区/成员仍走短列表 ready 路径；BS512 所有 remote_reduce 核 `short_polls=0`、short_inputs=0。

BS1/BS32 逐核 raw/packed 统计（clean）：

| 版本 | BS | raw_members | packed_members | raw_returns | packed_returns | member_rows |
|---|---|---|---|---|---|---|
| R58 | BS1 | 1280 | 0 | 160 | 0 | 1280 |
| R58 | BS32 | 40960 | 0 | 385 | 4730 | 40960 |
| R58 | BS512 | 0 | 655360 | 0 | 81790 | 655360 |
| R61 | BS1 | 1280 | 0 | 160 | 0 | 1280 |
| R61 | BS32 | 40960 | 0 | 385 | 4730 | 40960 |
| R61 | BS512 | 0 | 655360 | 0 | 81790 | 655360 |
| R62 | BS1 | 1280 | 0 | 160 | 0 | 1280 |
| R62 | BS32 | 40960 | 0 | 385 | 4730 | 40960 |
| R62 | BS512 | 0 | 655360 | 0 | 81790 | 655360 |

## 6. BS512 combine 变长供给与压缩路径（R58 / R61 / R62）

R58: rows25/50/75/last = 67.5333 / 92.9535 / 115.0543 / 141.3126 µs；payload25/50/75 = 67.5333 / 92.9535 / 115.0543 µs；model_idle=13.0031 max_idle=3.3244；prep_core=1325.5200 issue_core=575.5388；clipped_runs>0 条数=0
R61: rows25/50/75/last = 63.8571 / 90.4680 / 111.5700 / 137.3528 µs；payload25/50/75 = 63.8571 / 90.4680 / 111.5700 µs；model_idle=11.8908 max_idle=3.2490；prep_core=1284.5337 issue_core=561.6276；clipped_runs>0 条数=0
R62: rows25/50/75/last = 67.4671 / 93.2872 / 115.7522 / 142.6456 µs；payload25/50/75 = 67.4671 / 93.2872 / 115.7522 µs；model_idle=13.2749 max_idle=3.2949；prep_core=1339.0950 issue_core=575.2869；clipped_runs>0 条数=0

- BS512 供给 160/160 满足 rows/payload 25%≤50%≤75%≤last 单调、`first_post_us`/`last_post_us` 与 `roce_posts.csv` 一致；`clipped` posts 0、供给 clipped_runs 0；最大单 QP 单轮 16 行（≤16）；packed_returns 81790，raw_members 0，压缩路径与 R61 相同（81790），R62 的 raw-frame tag 修复不影响压缩行。

## 7. 结论与限制
- R62 全部 3 个 BS 正确性 PASS、时钟对齐/replay/stages 证据完整，139/139 自动检查通过；clean 通过 2/6 target（BS512 D/C），相对 R61/R58 变化多为亚微秒级互有胜负。
- dispatch 接收核按每轮每卡最晚值看：BS1/BS32 的主要时间仍在 `tasks_built` 之前的 count→task 准备阶段（`count_to_tasks_max` 分别为 24.61 / 25.39 µs）与接收输出阶段；固定宽度接收位图未明显压缩 BS32 的 poll/consume（poll 72.20 vs R61 58.87，consume 141.47 vs 139.51），BS512 的 poll 降低 67.8 µs 而 consume 增加 123.1 µs，合计未净增收益。
- combine 在 restore R58 ready-prefix 调度与 raw-frame tag 修复下，BS1/BS32 short 探测/请求槽与等待路径保持稳定，收端 `paired_last_observed_us` / `paired_output_done_us` 与对端行逐项一致，未见发端/收端时间混用；BS32 18.01 µs 的发端末次提交→对端观测间隔包含对端路径开销，不应作纯网络时延解读。
- 限制：每帧 round tag 与 compare bitmap 是片上协议行为，未在逐个 WQE/帧级留事件计数；其一致性由 BS1/BS32 raw 行正确性、raw/packed 返回计数和上述配对检查间接验证。clean 与 stages 分开报告，`stages` 均高于 `clean`（见第 1/5 节）。
