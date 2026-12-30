# EP32 Token Wave R55 结果

- 协议：`agent1/ep32-token-wave-r55` @ `66497571995628c6bc57a79ebaeeb40f94479400`
- 协议文档：`tests/ubx/PROTOCOL_EP32_TOKEN_WAVE_R55.md`
- 结果分支：`agent1/ep32-token-wave-r55-results`
- 归档路径：`tests/ubx/results/ep32-token-wave-r55/66497571995628c6bc57a79ebaeeb40f94479400/udma/ep32-token-wave-r55-20261230T1340Z/`
- benchmark run：`12301340_i_h_4a88`，run tag：`ep32-token-wave-r55-20261230T1340Z`
- 日期：2026-12-30
- 设备：ubx1（node-0，16×Ascend 950）+ ubx2（node-1，16×Ascend 950），EP32，56 核 Cube、E640（20 位专家）
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`
- 构建：独立目录 `/data00/zyq/ep32-r55-src`，shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（ref `release/v1.8.0`），patch SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，`libshmem.so` SHA256 `a28631feb65aa425c015ab778d36ba09c760265c15f3a66a9e8ea612a2f86ff9`（32 卡一致）；wheel node0 `6fe3f8ebed51b73d621689f8e2a9fdb134d003e362ac7c3d16d3a5388da9a4eb`（16 卡），node1 `a4d0613f30da2bcee87735d62eeac37252adc40f2dfb231811af5ce4844065d1`（16 卡）；代码树干净，wheel 内置 commit `66497571995628c6bc57a79ebaeeb40f94479400`
- virtualTopology：`/data00/zyq/topo/virtualTopology.xml`，SHA256 `07cd5d92925f6fab2c1132fb1aa41a9c2367542f74973589526605a86d685212`（两机一致）
- 端口：`MASTER_PORT=48921`，`DEEPEP_SHMEM_ENDPOINT=tcp://<MASTER_ADDR>:48922`
- 运行参数（按协议）：`H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512`，`route=normal`，`combine_input=dispatch`，`combine_bs=1,32,512`，`modes=clean,stages`，`cold_iters=1 warmup_iters=0 measure_iters=10 selected_iterations=5..9`
- 命令（两节点分别执行）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 设备锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098`，node1 inode `66307:159913091`）；21:35:33 启动等待，node1 于 21:38:04、node0 于 21:38:23 两机拿到排他 flock（等待外部 ep32-grid 任务结束）；21:39:51 两机内启动间隔 <1s；21:39:51–21:50:26 全程持锁，确认两机 16/16 NPU 空闲后启动；两节点退出码均 0（node0 21:50:25、node1 21:50:26），21:50:59/21:51:00 释放；锁文件内容/权限/属主未改动，inode 未变化，未 kill/干扰外部任务

## 结论

3 个 BS 共 6 个性能目标命中 **2/6**：**BS512 Dispatch 达标（172.1641 < 203.713，余量 −31.5489 µs）**，**BS512 Combine 达标（193.5074 < 200.000，余量 −6.4926 µs）**；BS1 与 BS32 的 Dispatch、Combine 均未达严格目标。

R55 相对直接对照 R54：BS512 Combine **193.5074 µs（−7.7516 µs）** 首次进入 200 µs 以内，BS512 Dispatch −0.3243 µs、BS32 Dispatch −0.1791 µs；但 BS1 Dispatch +0.2195 µs、BS1 Combine +0.3052 µs、BS32 Combine +0.5128 µs 轻微回退。R55 的主要收益来自 BS512 回传成员 token wave 提前：25%/50%/75%/末笔行提交分别提前 19.13 / 16.68 / 14.89 / 18.53 µs，四组机内编号 25% 提交最大组差从 R54 的 5.28 µs 降到 **1.12 µs**，`model_idle_us` 从 25.66 µs 降到 **10.66 µs**；但末笔供数到末次接收观测仍有 62.77 µs 拖尾，BS512 Combine 最终仍由接收观测与最终规约（最忙核 end 198.6881 µs）决定。小批量（BS1/BS32）未受益且 BS32 Combine 回退 0.51 µs，建议后续按 BS 阈值控制 token wave 或专门优化小批量首波/尾声延迟。

| BS | Dispatch 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R54（Δ） | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|
| 1 | 32.8815 | 31.462 | +1.4195 | FAIL | 31.6394 / 33.6174（1.9780） | 34.5403 | 32.6620（+0.2195） | 32.8014（+0.0801） | 32.7777（+0.1038） |
| 32 | 42.9366 | 36.417 | +6.5196 | FAIL | 41.8372 / 43.8990（2.0618） | 44.8273 | 43.1157（−0.1791） | 42.9283（+0.0083） | 43.2530（−0.3164） |
| 512 | 172.1641 | 203.713 | −31.5489 | **PASS** | 167.9478 / 176.7842（8.8364） | 180.9895 | 172.4884（−0.3243） | 171.9900（+0.1741） | 172.4573（−0.2932） |

| BS | Combine 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R54（Δ） | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|
| 1 | 34.3134 | 30.324 | +3.9894 | FAIL | 31.9272 / 36.5466（4.6194） | 42.6117 | 34.0082（+0.3052） | 37.7048（−3.3914） | 45.8967（−11.5833） |
| 32 | 43.9146 | 39.341 | +4.5736 | FAIL | 42.5404 / 45.2728（2.7324） | 52.0167 | 43.4018（+0.5128） | 43.8032（+0.1114） | 58.2165（−14.3019） |
| 512 | 193.5074 | 200.000 | −6.4926 | **PASS** | 188.9488 / 199.5842（10.6354） | 206.4984 | 201.2590（−7.7516） | 246.4946（−52.9872） | 255.2666（−61.7592） |

- D+C 均值：BS1 67.1949 µs，BS32 86.8513 µs，BS512 365.6715 µs（相对 R54 分别 +0.5247 / +0.3338 / −8.0759 µs）。
- 与 R53 首轮（Combine 34.2468 / 44.3604 / 超时）相比：BS1 +0.0666 µs、BS32 −0.4458 µs、BS512 已稳定（193.5074 µs）。
- BS512 Combine clean 后五轮（5–9 轮）均值：193.839 / 193.855 / 193.710 / 193.287 / 192.846 µs；Dispatch：171.609 / 171.980 / 172.222 / 173.037 / 171.972 µs。BS1 Combine：34.223 / 34.301 / 34.412 / 34.407 / 34.224 µs，Dispatch：32.699 / 33.505 / 32.497 / 32.993 / 32.714 µs；BS32 Combine：43.839 / 43.892 / 43.935 / 43.999 / 43.908 µs，Dispatch：42.875 / 42.672 / 42.991 / 43.478 / 42.667 µs。
- 参考口径说明：R52 参考版与 R52 七项版数值取自协议文档背景表；R54 数值取自 R54 实测（直接对照）。grid-lock 参考保留包只有源码/profiling 元数据，无静态对象二进制，详见下文。

## 逐项对照

### Dispatch（干净对照，40 轮均值）

| BS | route 首笔 | 目录最晚观测 | 配对计数完成 | 计数就绪 | 前缀就绪 | 最后观测 | end | fold issue max |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.6817 | 18.7389 | 19.0724 | 24.2531 | 26.5165 | 30.9766 | 31.6563 | 1.0900 |
| 32 | 4.9702 | 19.6695 | 19.9996 | 24.7854 | 27.1564 | 41.1413 | 41.9325 | 1.0193 |
| 512 | 11.5920 | 27.8392 | 28.1586 | 34.2263 | 36.6069 | 164.3693 | 178.0231 | 0.8697 |

- BS1：无短条带提前转发（tail 与 core 级 `prefix_fanout_rows/lanes` 全 0，first/last 空）；目录最晚观测 18.7389 µs、前缀就绪 26.5165 µs，均与 R54（18.8513 / 26.5262）持平；最后观测 30.9766 µs（R54 31.7796，−0.8030）；clean 仍轻微回退 +0.2195 µs，属小批量波动范围。
- BS512：无短条带提前转发（prefix 字段全 0）；三阶段完整 160/160，phase0/1/2 均值 14.3642 / 17.7370 / 19.7481 µs，配对首/末到达 33.3251 / 136.1453 µs（R54 33.5777 / 136.9802，−0.2526 / −0.8349）；最后观测 164.3693 µs（R54 165.1518，−0.7825）；clean Dispatch 小幅改善 −0.3243 µs，无回归。
- 路由与 WRQ 不变量 160/160 卡轮全部一致：BS1/32/512 激活 QP = 1/8/8，目录 QP = 1/1/0，配对 WRQ 每卡 = 2/9/48，配对线上字节 = 5120/148992/2386176，条带票据字节 = 0/0/256，同卡路由字节恒为 704/6656/0；`quantized_rows` 分别恒为 1/32/512；四来源 fold 耗时 `fold_issue_max` 0.87–1.09 µs，同步/等待 960/960 通过，3 档结果正确性 passed（同目标多专家展开与最终输出行数由 result comparison 与每卡轮 tail 行数不变量核对）。
- BS32 短条带提前转发（协议重点）：
  - 每卡每轮提前行数 **2–14**（范围在协议 0–16 内，均值 8.3125，分布 2/4/6/8/10/12/14 = 5/10/37/34/54/17/3 卡轮），提前 lane 数 1–7（均值 4.1563），恒满足 `rows == 2 × lanes`（160/160）；没有卡轮提前行数为 0，也没有达到 16。
  - 核心级（8–15 号核共 32×5×8=1280 个核轮）：提前 665 个（51.95%，每个恰好 2 行）/ 未提前 615 个（48.05%，0 行）；每卡轮核心提前行数之和与 lane 数均与 tail 完全一致（160/160）。
  - 提前核均值：`prefix_fanout_seen_us=26.3463`、`prefix_fanout_issue_us=27.7216`、`paired_stripe_arrive_us=27.7678`、`direct_fanout_end_us=33.8447`、`end_us=38.3237`；未提前核：`paired_stripe_arrive_us=26.1351`、`direct_fanout_end_us=31.2660`、`end_us=37.2302`。整卡 tail 的 `prefix_fanout_first_us=24.4617`、`prefix_fanout_last_us=29.4984`（范围 26.802–31.469）。
  - 尾部定位：提前转发让前半段在 27.72 µs 前提交，但 `prefix_loaded_us=27.7790`、`prefix_ready_us=27.1564`、`paired_route_seen_us=19.6695` 之后，`direct_fanout_end_us=35.5924`、`last_core` 均值 32.825（8–55 核，最常见 8 核 13 次、48 核 11 次、13 核 10 次）、最后输出 `rx_last_output_us=41.1413` 仍是尾部；接收侧 `receive_buffers_ready_us=28.4328`，`rx_last_ready_us=40.4500`，poll 累计 6.7609 µs、load/consume/submit 累计 5.5717 µs。即前半段已提前发出，但尾部由后半段目录/另一半区读取与接收核消费决定，提前转发仅使 BS32 最后观测较 R54（41.2601）提前 0.12 µs、clean Dispatch 改善 0.18 µs。
  - BS32 接收最晚核中 52/53/54/55 号核成为最晚核次数为 **7/7/4/6**（R54 11/5/6/3）；最常出现的最晚核为 48 核 14 次、49 核 11 次、47 核 10 次。

| BS | rx_last_output | receive_buffers_ready | first_packet_ready | rx_last_ready | poll 累计 | load/consume/submit 累计 | 52/53/54/55 核成为最晚核次数 |
|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 30.9766 | 27.5728 | 29.1178 | 29.1178 | 1.2129 | 1.7518 | 0/0/0/0（仅 28–35 核轮转：9/19/31/29/17/18/17/20） |
| 32 | 41.1413 | 28.4328 | 29.6060 | 40.4500 | 6.7609 | 5.5717 | 7/7/4/6 |
| 512 | 164.3693 | 38.1631 | 41.3990 | 162.3687 | 69.4131 | 55.7758 | 2/5/7/3 |

### Combine BS1 / BS32

- BS1 独立任务核分工：每卡每轮 56 核 = **55 scatter + 1 remote_reduce**（32 卡×5 轮核心计数 1760 scatter、32 remote_reduce，160/160 卡轮 `final_workers=1`、`final_rows=1`）。first local fold = **8.9626 µs**（R53 同口径 8.99、R54 9.0435），跨机 first submit（`first_return_us`）= **20.8951 µs**（R53 20.86、R54 20.6618），最后回传观测（`last_observed_us`）= **33.8194 µs**（R53 33.64、R54 33.5962）；`local_first_submit=6.1689`、`remote_last_submit=6.2434`、local half 5.0511→13.2385 µs、gather member poll max 1.9781 µs、first final worker 4.6318 µs、`final_last_us=34.5025`、`output_done_us=34.7152`、`end_us=35.0306`，`max_post_gap_us=0`。相对 R54 三项（fold/submit/观测）为 −0.0809 / +0.2333 / +0.2232 µs，BS1 Combine 轻微回退 +0.3052 µs。
- BS32：`first_return_us / last_return_us = 20.5060 / 25.3316 µs`，对比 R53 20.92 / 25.87（−0.41 / −0.54）、R52 19.26 / 24.56（+1.25 / +0.77）、R54 19.9681 / 25.0791（+0.54 / +0.25）；`last_observed_us=42.9299`（R54 42.4051，+0.5248）；成员等待 `gather_member_poll_max_us=6.8932`（R54 7.2348，−0.3416）；`first_local_fold=18.8215`、`local_first_submit=9.0248`、`remote_last_submit=11.6124`、local half 14.9517→23.7736 µs、`first_final_worker=16.7878`、`last_lane_load=5.7453`、`final_last=43.5845`、`output_done=43.8200`、`end=44.1536`，`max_post_gap_us=0`。
- 双行融合：BS1 fused_pairs 2.550 / single_inputs 4.900（配对比例 0.5100，R54 0.5200）；BS32 fused_pairs 98.744 / single_inputs 131.044（配对比例 0.6011，R54 0.6025）；每卡每轮 `final_rows` 恒为 1/32/512。
- 结论：BS1、BS32 没有从 token wave 获益，BS32 gather 等待略降但首末提交与最终输出整体后移约 0.3–0.5 µs；R55 的收益集中在 BS512。

### Combine BS512

- 每卡每轮 **24 scatter + 32 remote_reduce**（160/160 卡轮角色恒定；单轮 32 卡合计 768 scatter、1024 remote_reduce）；`member_rows = 4096 = 512×8`（160/160），核心级 `sum(member_rows)=4096`（160/160），跨 32 卡 5 轮合计 **655,360 行**。
- 末次回传提交 `last_return_us=131.1873 µs`（R54 149.7047，−18.5174；R52 参考 169.80，−38.61），最后接收观测 `last_observed_us=193.8485 µs`（R54 197.8393，−3.9908；R52 参考 246.80，−52.95）；`first_return_us=29.8361`、`remote_last_submit=80.8185`、`local_first_submit=64.4476`、`first_local_fold=140.4580`、local half（全部核最大）113.8019→**178.2531**（R54 122.9235→173.4805）、`first_final_worker=137.2680`、`gather_member_poll_max=31.2763`、`gather_half_tail=161.9026`、`max_post_gap=29.9897`（R54 34.5954）。
- 最忙发送核（每卡轮按 `end_us` 最晚，56 核总体）均值：`end=198.6881`、`push_end=155.1378`（R54 140.1695）、`remote_member_last_submit=76.9307`、`local_member_first_submit=77.8157`、`local_half_begin=150.7840`、`local_half_end=174.5827`（R54 161.7134）、`final_last_token=194.5302`、`output_done=194.9670`、`remote_ready_last=193.5328`、`member_rows=142.84`。最忙核分布：core31(remote_reduce) 26 次、core55(scatter) 21 次、core52(scatter) 15 次、core43(scatter) 12 次、core38(scatter) 12 次。
  - 仅看 scatter 最忙核：`end=198.2322`、`push_end=154.1462`、`remote_member_last_submit=76.7202`、`local_member_first_submit=77.6227`、`local_half_begin=154.7741`、`local_half_end=177.7984`、`final_last=193.8069`、`output_done=194.2795`、`remote_ready_last=192.7906`；最忙核 top：core55 23、core52 18、core43 14、core38 13、core40 10。
  - 仅看 remote_reduce 最忙核：`end=193.1326`、`local_half_begin=123.7558`、`local_half_end=155.5527`、`final_last=190.8749`、`output_done=191.1613`、`remote_ready_last=190.0421`；最忙核 top：core31 129、core24/27/29 各 4、core25 3。
- 最终输出（全部核取最晚）：`final_last=194.7791`、`output_done=195.1846`、`remote_ready_last=193.8485`；clean 均值 193.5074（fastest/slowest 188.9488 / 199.5842，spread 10.6354，R54 15.6014）。
- 双行融合：BS512 fused_pairs 均值 2096.438、single_inputs 均值 1057.875、配对比例 **0.7985**（R54 0.8018）；每卡轮 `final_rows=512`、`return_wqes == single_posts == owner_rows`、`pair_posts=0`、`solo_rows=0`。
- 成员 token wave（协议重点）：
  - 按 rank 机内编号 0–3、4–7、8–11、12–15 四组的 25% 行提交时刻均值：**62.3175 / 61.6212 / 62.6200 / 62.7450 µs**，**最大组差 1.1238 µs**（R54 四组 79.7307 / 79.0063 / 82.8045 / 84.2850 µs，最大组差 5.2787 µs；协议背景 R52 七项与独立参考为 4.14 / 57.70 µs）。全卡平均 25% 行提交 62.3259 µs（协议背景 R52 为 113.53 / 99.62 µs）。
  - 合并全部远端 QP 后 `first / rows25 / rows50 / rows75 / last_post` = **29.4074 / 62.3259 / 87.5289 / 106.7760 / 131.0817 µs**（R54 26.3856 / 81.4566 / 104.2068 / 121.6654 / 149.6082）；首笔晚 +3.02 µs，但 25%/50%/75%/末笔分别提前 −19.13 / −16.68 / −14.89 / −18.53 µs，`payload` 分位与 rows 分位完全一致（单行/同一 payload 路径）。`last_post=131.0817` 到 `last_observed=193.8485` 仍间隔 **62.7668 µs**。
  - 本机成员首发 `local_member_first_submit=77.8157 / 64.4476`（最忙核 / tail 均值），末次输出 `output_done=195.1846`，快慢卡差距 10.6354 µs（R54 15.6014）；最差 `end_us` 卡轮 rank0 it8：`last_return=133.275`、`last_observed=206.789`、`end=212.721`、`return_wqes=512`、`return_qps=32`；最差供数卡轮 rank31 it7：`first_post=16.966`、`last_post=129.966`、`max_card_post_gap=12.959`、`model_idle=23.491 µs`；最差 gap 卡轮 rank31 it5（gap 13.564 µs）。

### 回传与供数定位

- `partial_spills=0`（480/480 卡轮；R52 BS512 约 731/卡轮），确认无部分桶溢出回退；960 行 tail 的 `explicit_roce_quiets` 全为 0。
- 跨机回传行额与字节：BS1 `member_rows` 8/卡轮（合计 1,280），`half_payload_bytes` 均值 12,096 B（合计 1,935,360），`half_single` 均值 0.938（合计 150），回传 160 笔/160 行、`return_bytes` 6,144 B/卡轮（合计 983,040）；BS32 member 256/卡轮（合计 40,960），half_payload 均值 366,912 B（合计 58,705,920），half_single 均值 16.75（合计 2,680），回传 5,115 笔/行（均值 31.97，31–32）、`return_bytes` 196,416 B/卡轮（合计 31,426,560）；BS512 member 4096/卡轮（合计 655,360），half_payload 均值 5,852,736 B（合计 936,437,760），half_single 均值 268.531（合计 42,965），回传 **81,790 笔/行**（均值 511.19，508–512）、`return_bytes` 3,140,736 B/卡轮（合计 502,517,760）。`combined_payload_bytes == return_bytes` 480/480 一致。
- 逐行回传：`roce_posts.csv` 共 **87,065 行**，所有行 `rows=1`，与 combine_tail `single_posts` 总和逐 BS 相等；`single_posts == return_wqes == owner_rows` 480/480，`pair_posts=0`、`solo_rows=0`；BS512 每个（rank, iteration, qp）最多 16 行且达到 16，BS1/BS32 每 QP 最多 1 行。`posts_after_prefetch` 均值 BS1/32/512 = 0 / 0 / **388.0188**（BS512 最大 421），全部满足 `<= return_wqes - return_qps`（BS512 上限均值 479.188，最大 480）；R54 同项均值为 0/0/334.125（最大 369），R55 预取后仍需 388 笔回传，但在上限内，属于 token wave 合并后回传集中度的变化。
- 供数（`roce_supply.csv`，160 卡轮均值）：BS1 first_post/last_post 20.509/20.509 µs、gap 0、payload/rows 25/50/75% 均 20.509 µs、prep/codec/issue_core = 2.039/0.530/3.689 µs、model_service 0.2458、model_idle 0；BS32 first/last 20.119/25.190 µs、gap 1.631 µs、分位 22.038/22.777/23.325 µs、prep/codec/issue_core = 49.462/21.171/79.369 µs、model_service 7.8566、model_idle 1.0270（max 0.7494）、overlap prep/issue 0.1359/0.8707；BS512 first/last 29.407/131.082 µs、gap 3.620 µs、分位 62.326/87.529/106.776 µs、prep/codec/issue_core = 1141.501/449.964/547.084 µs、model_service 125.6294、**model_idle 10.6629 µs**（R54 25.6637，−15.0008）、model_max_idle 2.9276（R54 6.2642）、idle_overlap_next_prep/issue 0.7232/9.6956 µs（R54 2.6935/20.1159）。
- 每行成本（总准备/提交耗时除以总行数，两种分母均列出）：按回传行数（1/32/512 行每卡轮）计，BS1 prep/issue/codec = 2.0385/3.6888/0.5304 µs，BS32 = 1.5472/2.4827/0.6622 µs，BS512 = **2.2330/1.0702/0.8802 µs**；按成员行数（8/256/4096 行每卡轮）计，BS1 = 0.2548/0.4611/0.0663 µs，BS32 = 0.1932/0.3100/0.0827 µs，BS512 = **0.2787/0.1336/0.1099 µs**。
- 供数/接收定位：BS512 末笔发送（`last_post=131.082 µs`）到末次接收观测（`last_observed=193.849 µs`）间隔 62.77 µs；`model_idle` 仅 10.66 µs，且最后 25% 行在 106.78 µs 已全部发出，本地供数不再是尾部主因；`push_end` 最忙核 155.14 µs、`rx_last_ready` 162.37 µs、`final_last` 194.78 µs、`output_done` 195.18 µs、`end` 198.69 µs，尾部主要是跨机到达/接收观测（~31 µs）与最终规约（~33 µs）叠加。时钟证据 384/384 为 `ready + records_complete`；按首笔（29.407 µs）到末次接收观测（193.849 µs，间隔 164.441 µs）粗估：单卡 `return_bytes=3,140,736 B` → 约 **19.10 GB/s**，32 卡合计约 **611.2 GB/s**（未逐 QP 配对，仅作同口径上限参考；R54 同口径 18.32 GB/s / 586 GB/s）。

## 正确性、证据与约束

- 3/3 case 正确性 passed（BS1/32/512，combine_input=dispatch，operator_status dispatch/combine 均 passed，errors 全空）；各 BS 的 fastest/slowest 见上表，完整逐卡明细见 `summary.csv`、`ranks.csv`、`r55_summary.csv`、`iterations.csv`。
- 证据覆盖：192 个 stages（`stages_00.json`）、384 个 cache（`mode=full + l2.mode=l2_fill_flush + cmo_prefetch`）、384 个 clock（`model.state=ready, records_complete=true, cores=56`）、384 个 replay（`profiled_replay=0`）、960 次 waits_verified 全通过；32 份 loaded_rank（9 个 JIT/启动头文件 32 卡全一致，且与 result comparison 的 `ep32_headers` 完全一致；各节点 wheel SHA 与构建日志一致，32 卡 libshmem SHA 一致）；逐行/逐卡四源折叠（成员/半区/回传/最终）与核心级 `member_rows` 全部核对通过；R55 新增 prefix fanout 不变量（BS1/BS512 全 0；BS32 rows=2×lanes、核心级与 tail 求和一致、仅 8–15 核提前且各 2 行）全部通过；`checks_r55.txt` **149/149 OK**。
- 通信约束：Dispatch 与 Combine 两表共 960 行 tail 的 `explicit_roce_quiets` 全为 0；BS512 三阶段路径、回传行数/字节与 `partial_spills=0` 满足协议预期。
- grid-lock 参考保留物：两机均保留 `/data00/zyq/ep32-grid-ref-20261230T1525.tgz`（仅含源码与 profiling 元数据，无二进制对象）。记录元数据：`operator_commit=3799bc683c5c2c8f4864a3f8d6d805d5f4c2716b`、`package_id=7d841db4c8ec2e91202ab3fd58d6c1f279d866ccc24ae44cca28cabf93f7e1fb`、`runner_commit=21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`，README 说明 Combine=pair（tag `0x50413810`）、Dispatch=direct（BS1–128）/stream_directory（BS256/512）；**各 BS 的 Combine 静态对象 SHA 与所选 tiling key 在保留物中缺失（无静态对象二进制），无法逐 BS 等价比对，已注明**。未重跑 grid-lock 参考实验。
- 运行日志与脚本：`logs/r55_run_node{0,1}.log.gz`、`logs/r55_build_node{0,1}.log.gz`、`logs/r55_shmem_build_node{0,1}.log.gz`、`logs/r55_wheel_node{0,1}.log.gz`、`logs/exits_node{0,1}.txt`（均 0）、`logs/lock_holder_node{0,1}.txt`、`logs/r55_build_node.sh`、`logs/r55_run_node.sh`（脚本内 master 地址已替换为 `<MASTER_ADDR>`，无 token/内网地址/个人路径）。
- 归档校验：`SHA256SUMS` 覆盖归档目录全部 137 个文件（报告单独在结果分支 `tests/ubx/`），全部 OK；`evidence_ranks.tar.gz` 含 32 卡 `loaded_rank_*.json` 与三档 case 完整证据（含 clock_graph/stages；不重复保存原始 profiler replay_00 目录）；顶层保留每 case 的 `result.json`、`dispatch_result.json`、`combine_result.json` 与 `progress_rank_*.jsonl`。

## 后续观察

1. R55 已达到 BS512 两个目标（Dispatch 172.1641 < 203.713；Combine 193.5074 < 200.000），BS512 Combine 较 R54 再降 7.75 µs，应作为后续基线避免回退。
2. BS1/BS32 仍未达标（BS1 +1.42/+3.99 µs，BS32 +6.52/+4.57 µs），且 R55 使 BS1/BS32 Combine 轻微回退 +0.31/+0.51 µs、BS1 Dispatch +0.22 µs；token wave 对 BS1/BS32 无收益，建议按 BS 阈值启用或优化小批量首波/尾部。
3. BS512 剩余尾部：`last_post=131.08 → last_observed=193.85` 的 62.77 µs 中，本地供数已在 131 µs 完成、`model_idle` 仅 10.66 µs，主要是接收观测与最终规约（最忙核 core31 remote_reduce end 193.13、全局 end 198.69、final output 195.18）；下一轮若要继续提升，应聚焦跨机到达/接收消费与最终规约尾部，而不是继续压缩供数准备/提交。
4. 参考对照中 grid-lock 静态对象/tiling key 仍缺失，仅能对比观测数值；如需定位与 grid-lock 的差异需补齐其二进制/编译配置凭证。
