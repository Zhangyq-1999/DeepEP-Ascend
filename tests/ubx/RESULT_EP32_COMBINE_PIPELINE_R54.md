# EP32 Combine Pipeline R54 结果

- 协议：`agent1/ep32-combine-pipeline-r54` @ `347e1331cbb9f997e4bc2af995207a694c45fcbc`
- 协议文档：`tests/ubx/PROTOCOL_EP32_COMBINE_PIPELINE_R54.md`
- 结果分支：`agent1/ep32-combine-pipeline-r54-results`
- 归档路径：`tests/ubx/results/ep32-combine-pipeline-r54/347e1331cbb9f997e4bc2af995207a694c45fcbc/udma/ep32-combine-pipeline-r54-20261230T1245Z/`
- benchmark run：`12301254_ozu1phzl`，run tag：`ep32-combine-pipeline-r54-20261230T1245Z`
- 日期：2026-12-30
- 设备：ubx1（node-0，16×Ascend 950）+ ubx2（node-1，16×Ascend 950），EP32，56 核 Cube、E640（20 位专家）
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`
- 构建：shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（ref `release/v1.8.0`），patch SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，`libshmem.so` SHA256 `3baa467f7c86941ae5787b43974ab36edc781c6f943898916cdfc3c4e0afcd8c`（32 卡一致）；wheel node0 `2bd654b4807eafa9155b5b214d768230583687e03b06967471d46559e6ccf830`（16 卡），node1 `ca6b842de7af55f139de9daf9b9ebbe3dc3f07980e8ca797d9fb66a64bd04219`（16 卡）；代码树干净，wheel 内置 commit `347e1331cbb9f997e4bc2af995207a694c45fcbc`
- 端口：`MASTER_PORT=48871`，`DEEPEP_SHMEM_ENDPOINT=tcp://<master>:48872`
- 运行参数（按协议）：`H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512`，`route=normal`，`combine_input=dispatch`，`combine_bs=1,32,512`，`modes=clean,stages`，`cold_iters=1 warmup_iters=0 measure_iters=10 selected_iterations=5..9`
- 命令（两节点分别执行）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 设备锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098`，node1 inode `66307:159913091`）；20:52:29/20:52:47 两机拿到排他 flock，20:53:34 两机内启动间隔 <1s；20:53:34–21:04:12 全程持锁，测试窗口结束后 21:04:27 释放；锁文件内容/权限/属主未改动，inode 未变化
- 外部任务：运行前 ubx2 上 ep32-grid lane24/head1 等外部任务占卡并持有同一把锁，已等待其释放后再拿锁；ubx1 NPU0 有短暂的 yxh 进程，在启动前已退出。启动时两机 16/16 NPU 空闲，无 kill/干扰外部任务

## 结论

3 个 BS 共 6 个性能目标命中 1/6：**BS512 Dispatch 达标（172.4884 < 203.713，余量 −31.2246 µs）**；BS1/BS32 的 Dispatch 与 Combine、BS512 Combine 未达严格目标，其中 BS512 Combine 为 **201.2590 µs**，距 200.000 µs 目标仅差 **+1.2590 µs**，但相对 R52 参考版 246.4946 µs 提升 **−45.2356 µs**、相对 R52 七项版 255.2666 µs 提升 **−54.0076 µs**；三档 Combine 相对 R52 七项版分别改善 −11.8885 / −14.8147 / −54.0076 µs，R54 规约流水线正确性、供数/回传结构检查和证据覆盖全部通过。

| BS | Dispatch 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|
| 1 | 32.6620 | 31.462 | +1.2000 | FAIL | 31.7762 / 33.6078（1.8316） | 35.3500 | 32.8014（−0.1394） | 32.7777（−0.1157） |
| 32 | 43.1157 | 36.417 | +6.6987 | FAIL | 42.4570 / 44.0140（1.5570） | 44.9285 | 42.9283（+0.1874） | 43.2530（−0.1373） |
| 512 | 172.4884 | 203.713 | −31.2246 | **PASS** | 169.9050 / 176.5084（6.6034） | 181.8354 | 171.9900（+0.4984） | 172.4573（+0.0311） |

| BS | Combine 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|
| 1 | 34.0082 | 30.324 | +3.6842 | FAIL | 31.8690 / 36.5944（4.7254） | 42.3746 | 37.7048（−3.6966） | 45.8967（−11.8885） |
| 32 | 43.4018 | 39.341 | +4.0608 | FAIL | 42.7298 / 44.5618（1.8320） | 51.4669 | 43.8032（−0.4014） | 58.2165（−14.8147） |
| 512 | 201.2590 | 200.000 | +1.2590 | FAIL | 195.0224 / 210.6238（15.6014） | 207.5204 | 246.4946（−45.2356） | 255.2666（−54.0076） |

- D+C 均值：BS1 66.6702 µs，BS32 86.5175 µs，BS512 373.7474 µs。
- 与首轮 R53（Combine 34.2468 / 44.3604 / 超时）相比：BS1 −0.2386 µs、BS32 −0.9586 µs、BS512 从超时恢复为 201.2590 µs（Dispatch 172.4884 vs 171.9859，+0.5025 µs）。
- 与机器上保留的 grid-lock balanced 参考（30.069 / 39.061 / 204.679 µs）仅作差距观察：BS1 +2.5930、BS32 +4.3408、BS512 −3.4200 µs；R54 与 grid-lock 为同机型同协议工作负载，但参考包本身无静态对象/编译配置凭证，仅记录观测值，不作等价比对结论。
- BS512 Combine clean 后五轮（5–9 轮）均值：201.542 / 201.361 / 201.311 / 200.976 / 201.105 µs，后五轮均值 201.2590 µs；Dispatch：172.748 / 172.854 / 172.145 / 172.533 / 172.162 µs。BS1 Combine 后五轮 33.719 / 33.822 / 34.090 / 34.228 / 34.182 µs；BS32 Combine 后五轮 43.262 / 43.523 / 43.331 / 43.530 / 43.364 µs。

## 逐项对照

### Dispatch（干净对照，40 轮均值）

| BS | route 首笔 | 目录最晚观测 | 配对计数完成 | 计数就绪 | 前缀就绪 | 最后观测 | end | fold issue max |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.7127 | 18.8513 | 19.0589 | 24.2841 | 26.5262 | 31.7796 | 32.4189 | 1.1196 |
| 32 | 5.0351 | 19.6692 | 19.8997 | 24.8446 | 27.1756 | 41.2601 | 42.0023 | 1.2843 |
| 512 | 11.3000 | 27.4440 | 27.6556 | 33.9209 | 36.3759 | 165.1518 | 178.8293 | 1.0618 |

- BS1 目录最晚观测与计数就绪前缀已回到 R52 参考版水平（18.85 / 26.53 µs vs R52 18.67 / 26.42 µs；R53 为 24.92 / 33.51 µs）。
- BS32 计数就绪 24.8446 µs，距最后观测 16.4 µs；`remote_row_*` 字段在 dispatch_tail.csv 中已不存在（24 个辅助核移除确认）。
- 路由与 WRQ 不变量（160/160 卡轮全部一致）：BS1/32/512 激活 QP = 1/8/8，目录 QP = 1/1/0，配对 WRQ 每卡 = 2/9/48，配对线上字节 = 5120/148992/2386176，条带票据字节 = 0/0/256，同卡路由字节恒为 704/6656/0；`explicit_roce_quiets` 两表 960 行全为 0。
- 三档传输阶段完整性：BS512 全部 160/160 卡轮具备 phase0/phase1/phase2（均值 14.5024 / 17.7300 / 19.7499 µs）；配对首/末到达 33.5777 / 136.9802 µs。
- 最差卡轮（按 end_us）：BS1 rank17 it9 35.415 µs（last obs 34.681）；BS32 rank14 it9 45.379 µs（last obs 41.974）；BS512 rank5 it6 185.174 µs（last obs 166.235）。
- 接收最晚核（每卡每轮按 rx_last_output_us 最晚的接收核）均值：

| BS | rx_last_output | receive_buffers_ready | first_packet_ready | rx_last_ready | poll 累计 | load/consume/submit 累计 | 52/53/54/55 核成为最晚核次数 |
|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 31.7796 | 28.0127 | 29.7887 | 29.7887 | 1.4197 | 1.9618 | 0/0/0/0（仅 28–35 核轮转） |
| 32 | 41.2601 | 28.4997 | 29.8595 | 40.5154 | 6.7514 | 5.6185 | 11/5/6/3 |
| 512 | 165.1518 | 38.2038 | 41.5713 | 163.0917 | 69.5584 | 56.2293 | 3/4/2/5 |

### Combine BS1 / BS32

- BS1 每卡 56 核分配为 55 scatter + 1 remote_reduce；first local fold = 9.0435 µs，跨机 first submit（first_return_us）= 20.6618 µs，最后回传观测 = 33.5962 µs（R53 同口径 8.99 / 20.86 / 33.64 µs）；local_first_submit 6.2328 µs、remote_last_submit 6.3109 µs、local half 5.0652→13.3303 µs、gather member poll max 2.0134 µs、first final worker 4.8909 µs、final_last 34.2724 µs、output_done 34.4896 µs、end 34.8057 µs。`max_post_gap_us=0`。
- BS32：first_return_us / last_return_us = 19.9681 / 25.0791 µs（R53 20.92 / 25.87 µs，R52 19.26 / 24.56 µs）；成员等待 `gather_member_poll_max_us=7.2348 µs`；first local fold 19.0140 µs、local_first_submit 8.8935 µs、remote_last_submit 11.3877 µs、local half 14.8984→23.6710 µs、first final worker 17.086 µs、last_lane_load 5.7327 µs、最终输出 final_last 43.0922 µs / output_done 43.3357 µs / end 43.6353 µs。`max_post_gap_us=0`。
- 双行融合：BS1 fused_pairs 2.600 / single_inputs 4.800（配对比例 0.5200）；BS32 fused_pairs 98.969 / single_inputs 130.594（配对比例 0.6025）；每卡每轮 `final_rows` 恰为 1/32/512。

### Combine BS512

- 每卡 24 scatter + 32 remote_reduce（160/160 卡轮角色恒定；单轮 32 卡合计 768 scatter、1024 remote_reduce）；末次回传提交 `last_return_us=149.7047 µs`、最后接收观测 `last_observed_us=197.8393 µs`（R52 参考版 169.80 / 246.80 µs，−20.10 / −48.96 µs）；first_return_us 26.8208 µs、remote_last_submit 82.3288 µs、local_first_submit 59.9177 µs、local half（全部核最大）122.9235→173.4805 µs、first final worker 141.1163 µs、gather member poll max 29.9288 µs、max_post_gap 34.5954 µs。
- 最忙发送核（每卡轮按 end_us 最晚，56 核总体）均值：end 199.7284 µs、push_end 140.1695 µs、remote_member_last_submit 73.1906 µs、local_member_first_submit 73.9423 µs、local_half_begin 138.5337 µs、local_half_end 161.7134 µs、final_last_token 198.1239 µs、output_done 198.4340 µs；最忙核分布（出现次数）：core3(remote_reduce) 14、core38(scatter) 11、core43(scatter) 9、core55(scatter) 9、core52(scatter) 8、core17(remote_reduce) 8。仅看 scatter 最忙核：end 198.8691 µs、push_end 136.2090 µs、remote_member_last_submit 71.3435 µs、local_member_first_submit 72.0424 µs、local_half_end 161.8283 µs、final_last 197.4279 µs（top: core38 21、core52 20、core54 12、core55 11、core45 11）；仅看 remote_reduce 最忙核：end 198.7195 µs、local_half_end 159.8849 µs、final_last 197.5020 µs（top: core3 23、core31 14、core17 12、core12 11、core26 10）。
- 最终输出（全部核取最晚）：final_last 198.4567 µs、output_done 198.7200 µs；成员等待与回传对齐满足所有 160/160 卡轮。
- 成员行数核对：每卡轮 `member_rows = 4096 = 512×8`（160/160），且每卡轮核心级 `sum(member_rows) = 4096`（160/160）；跨 32 卡 5 轮合计 655,360 行。
- 双行融合：BS512 fused_pairs 均值 2104.912、single_inputs 均值 1040.925、配对比例 0.8018；每卡轮 `final_rows=512`、`return_wqes == single_posts == owner_rows`、`pair_posts=0`、`solo_rows=0`。

### 回传与供数定位

- `partial_spills=0`（480/480 卡轮；R52 BS512 约 731/卡轮），确认无部分桶溢出回退。
- 跨机回传行额与字节（含填充/轮次统计）：BS1 `member_rows` 8 行/卡轮（合计 1,280），`half_payload_bytes` 均值 12,096 B（范围 6,144–12,288，合计 1,935,360），`half_single` 均值 0.938（合计 150），回传 160 笔/合计 160 行、`return_bytes` 均值 6,144 B（合计 983,040）；BS32 member 256/卡轮（合计 40,960），half_payload 均值 366,912 B（范围 344,064–393,216，合计 58,705,920），half_single 均值 16.75（合计 2,680），回传 5,115 笔/行、return_bytes 均值 196,416 B（合计 31,426,560）；BS512 member 4096/卡轮（合计 655,360），half_payload 均值 5,852,736 B（范围 5,738,496–5,971,968，合计 936,437,760），half_single 均值 268.531（范围 234–285，合计 42,965），回传 81,790 笔/行、return_bytes 均值 3,140,736 B（范围 3,121,152–3,145,728，合计 502,517,760）。`combined_payload_bytes == return_bytes` 全部卡轮一致（无额外填充字节）。
- 逐行回传：roce_posts.csv 共 87,065 行，所有行 `rows=1`，与 combine_tail 的 `single_posts` 总和逐 BS 相等；BS512 每个（rank, iteration, qp）最多 16 行且达到 16；`single_posts == return_wqes == owner_rows` 480/480 卡轮，`pair_posts=0`、`solo_rows=0`。`posts_after_prefetch` 均值 BS1/32/512 = 0/0/334.125（BS512 最大 369），全部满足 `<= return_wqes - return_qps`（BS512 上限均值 479.188）。
- 供数（roce_supply.csv，160 卡轮均值）：BS1 first_post/last_post 20.283/20.283 µs、max_card_post_gap 0、payload/rows 25%/50%/75% = 20.283/20.283/20.283 µs、model_service 0.246 µs、model_idle 0；BS32 first_post/last_post 19.589/24.941 µs、max_card_post_gap 1.734 µs、payload/rows 分位 = 21.707/22.487/23.063 µs、model_service 7.857 µs、model_idle 1.150 µs、model_max_idle 0.866 µs、idle_overlap_next_prep/issue 0.149/0.949 µs；BS512 first_post/last_post 26.386/149.608 µs、max_card_post_gap 7.046 µs、payload/rows 25%/50%/75% = 81.457/104.207/121.665 µs、model_service 125.629 µs、model_idle 25.664 µs、model_max_idle 6.264 µs、idle_overlap_next_prep/issue 2.694/20.116 µs；单行 prepare/issue 成本 BS1 10.770/4.051 µs、BS32 1.155/0.424 µs、BS512 0.109/0.047 µs（codec_stall/row 0.0067 µs）。BS512 最差供数卡轮：rank12 it7，first_post 23.654、last_post 164.619、max_card_post_gap 10.176、model_idle 31.150 µs；最差 end_us 卡轮：rank30 it5，last_return 155.401、last_observed 206.935、end 208.090、return_wqes 511、return_qps 32。
- 供数/接收定位：BS512 末笔发送（last_post 149.608 µs）到末次接收观测（197.839 µs）仍间隔 48.23 µs；model_idle 25.664 µs（其中 issue 侧 20.116 µs 与下一笔重叠），最后 25% 行在 121.665 µs 已供完，但接收观测仍拖到 197.839 µs，尾部主要由跨机到达/接收核观测延迟构成，不可判为本地供数不足。时钟证据 384/384 为 `ready + records_complete`；按发送端首笔（26.386 µs）到末次接收观测（197.839 µs，间隔 171.453 µs）粗估：单卡 payload 3,140,736 B → 约 18.32 GB/s，32 卡合计约 586 GB/s（未逐 QP 配对，仅作同口径上限参考）。

## 正确性、证据与约束

- 3/3 case 正确性 passed（BS1/32/512，combine_input=dispatch，operator_status dispatch/combine 均 passed，errors 全空）；各 BS 的 fastest/slowest 见上表，完整逐卡明细见 `summary.csv`、`ranks.csv`、`r54_summary.csv`、`iterations.csv`。
- 证据覆盖：192 个 stages（`stages_00.json`）、384 个 cache（`mode=full, l2_fill_flush, cmo_prefetch`）、384 个 clock（`model.state=ready, records_complete=true, cores=56`）、384 个 replay（`profiled_replay=0`）、960 次 waits_verified 全通过；32 份 loaded_rank（9 个 JIT/启动头文件 32 卡全一致，且与 result comparison 的 `ep32_headers` 完全一致）；逐行/逐卡四源折叠（成员/半区/回传/最终）与核心级 member_rows 全部核对通过（checks_r54.txt 131/131 OK）。
- 通信约束：960 行 tail 的 `explicit_roce_quiets` 全为 0（Dispatch 与 Combine 均未插入显式 Quiet）；BS512 三阶段路径、回传行数/字节与 `partial_spills=0` 满足协议预期。
- grid-lock 参考保留物（`/data00/zyq/ep32-grid-ref-20261230T1525.tgz`）仅含源码 `operator_commit=3799bc683c5c2c8f4864a3f8d6d805d5f4c2716b`、`package_id=7d841db4c8ec2e91202ab3fd58d6c1f279d866ccc24ae44cca28cabf93f7e1fb` 与 profiling 元数据（`runner_commit=21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`），README 记录 combine=pair（tag `0x50413810`）、dispatch=direct（BS1–128）/stream_directory（BS256/512）；**各 BS 的 Combine 静态对象 SHA、tiling key 选择在保留物中缺失（无二进制对象），已注明**。
- 运行日志与脚本：`logs/r54_run_node{0,1}.log.gz`、`logs/r54_build_node{0,1}.log.gz`、`logs/r54_shmem_build_node{0,1}.log.gz`、`logs/r54_wheel_node{0,1}.log.gz`、`logs/exits_node{0,1}.txt`（均 0）、`logs/lock_holder_node{0,1}.txt`、构建/运行脚本。
- 归档校验：`SHA256SUMS` 覆盖归档目录全部 137 个文件，全部 OK；`evidence_ranks.tar.gz` 含脱敏后的逐卡证据（不重复保存原始 profiler replay_00 目录）。

## 后续观察

1. BS1/BS32 的 Dispatch 与 Combine 仍未达协议目标：BS1 Combine 34.0082（目标 30.324，+3.684），BS32 Combine 43.4018（目标 39.341，+4.061），BS32 Dispatch 43.1157（目标 36.417，+6.699）。
2. BS512 Combine 已从上轮超时稳定通过并接近目标（+1.259 µs），且三档 Combine 相对 R52 均大幅提升（−11.89 / −14.81 / −54.01 µs）；BS512 末笔回传提交相对 R52 提前 20.10 µs、最后接收观测提前 48.96 µs，尾部仍受末 48 µs 跨机到达/接收观测拖尾影响。
3. 建议下轮协议聚焦 BS512 Combine 最后 1.26 µs 与 BS1/BS32 的小批量规约/回传路径；不建议再放宽正确性或跳过 clock/cache 证据要求。
