# EP32 Short Overlap R56 结果

- 协议：`agent1/ep32-short-overlap-r56` @ `5e94a3e9eb12165dce2980f9b5ecc52273f5fb40`（父版本 R55 `66497571995628c6bc57a79ebaeeb40f94479400`）
- 协议文档：`tests/ubx/PROTOCOL_EP32_SHORT_OVERLAP_R56.md`
- 结果分支：`agent1/ep32-short-overlap-r56-results`
- 归档路径：`tests/ubx/results/ep32-short-overlap-r56/5e94a3e9eb12165dce2980f9b5ecc52273f5fb40/udma/ep32-short-overlap-r56-20261230T1358Z/`
- benchmark run：`12301402_s221hccq`，run tag：`ep32-short-overlap-r56-20261230T1358Z`
- 日期：2026-12-30
- 设备：ubx1（node-0，16×Ascend 950）+ ubx2（node-1，16×Ascend 950），EP32，56 核 Cube、E640（每卡 20 个专家）
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`
- 构建：独立目录 `/data00/zyq/ep32-r56-src`，shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（ref `release/v1.8.0`），patch SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，`libshmem.so` SHA256 `fcf1308d41269f6a8639303a806ffc451aa5dffc72a93fe2000a16ea9f6c598e`（构建/加载一致，32 卡一致）；wheel node0 `727edccf0b041e6b38d5128101653d9a2da81c814a92ffd740fbd49ec302039b`（16 卡），node1 `0970c3f781682f9827973bae757239f9f370e9d28fe7224ae714847484566652`（16 卡）；32 卡全部从本轮独立 `ep32-r56-tmp/<run-tag>/node{0,1}/` 包目录导入，源码 HEAD 为 `5e94a3e9...`
- virtualTopology：`/data00/zyq/topo/virtualTopology.xml`，SHA256 `07cd5d92925f6fab2c1132fb1aa41a9c2367542f74973589526605a86d685212`（两机一致）
- 端口：`MASTER_PORT=49321`，`DEEPEP_SHMEM_ENDPOINT=tcp://<MASTER_ADDR>:49322`
- 运行参数（按协议）：`H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512`，`route=normal`，`combine_input=dispatch`，`modes=clean,stages`，`cold_iters=1 warmup_iters=0 measure_iters=10 selected_iterations=5..9`
- 命令（两节点分别执行）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 设备锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098`，node1 inode `66307:159913091`）；21:58 起与外部 ep32-grid 共用同一把排他 flock，node1 于 21:58:45、node0 于 21:59:03 两机同时持有；22:01:51（node0）/ 22:01:53（node1）启动（间隔 2 s，启动前已确认两机 16/16 NPU 空闲且容器内无测试进程）；持锁覆盖全程至两机均退出，node0/node1 退出码均 0（22:12:24），22:12:54 两机释放；锁文件内容/权限/属主未改动，inode 未变化，未 kill/干扰外部任务

## 结论

3 个 BS 共 6 个性能目标命中 **2/6**：**BS512 Dispatch 达标（172.6108 < 203.713，余量 −31.1022 µs）**，**BS512 Combine 达标（193.9191 < 200.000，余量 −6.0809 µs）**；BS1 与 BS32 的 Dispatch、Combine 均未达严格目标。正确性 3/3 passed，`checks_r56.txt` 170/170 OK。

R56 相对直接对照 R55：
- BS1 Dispatch **32.1136 µs（−0.7679）**、Combine **33.9525 µs（−0.3609）**，D+C −1.1288 µs；
- BS32 Dispatch **41.9773 µs（−0.9593）**、Combine **43.9301 µs（+0.0155 持平）**，D+C −0.9440 µs；
- BS512 Dispatch **172.6108 µs（+0.4467）**、Combine **193.9191 µs（+0.4117）**，仍双项达标但较 R55 小幅回退，D+C +0.8584 µs。

相对 R54：BS1 D −0.5484 / C −0.0557；BS32 D −1.1384 / C +0.5283；BS512 D +0.1224 / C −7.3399。

机制定位：
- **Dispatch 短条带（BS32）**：提前转发仍 160/160 卡轮触发，提前行数 2–16（均值 8.8，R55 8.3125），提前核 704/1280（R55 665），early 核 `direct_fanout_end` 33.8447→29.2837（−4.56 µs），整卡 `direct_fanout_end` 35.5924→32.5926（−3.00 µs）；但 `prefix_loaded/tasks_built` 略增（+0.74/+0.77 µs）、`fold_issue_max` 1.0193→2.3633（+1.34 µs，未改善反升），尾部 `rx_last_output/end` 与 R55 基本持平（+0.03/+0.05 µs），clean 的 −0.9593 µs 未在打点尾部分解中完全体现。
- **Dispatch BS1 内联前缀**：`inline_prefix_rows` 160/160 卡轮恒为 8，落到 28–35 号 8 个接收核（每核每轮 1 行，共 1280 核轮），每卡轮最晚输出接收核 160/160 命中；但 `prefix_ready/tasks_built/rx_last_output` 较 R55 略增（+0.35/+0.17/+0.08 µs），BS1 clean −0.7679 µs 与打点/ stages（+0.19 µs）方向相反，不能完全归因于内联前缀，需按后续重复测量确认。
- **Combine 短输入 raw 回传（BS1/BS32）**：BS1 全部 raw（`raw_members=1280`、`raw_returns=160`、`packed_returns=0`），BS32 `raw_members=40960` 全部走 raw 行（`raw_returns=385`）、其余 4730 笔 packed 回传；payload 字节上升（BS1 6144→8704 B、BS32 196416→202576 B），但 BS1 `first_return/last_return` −1.89/−1.90 µs、`last_observed` −1.63 µs、`end` −1.52 µs，BS32 `first_return/last_return` −1.28/−0.61 µs、`last_observed` −0.81 µs；BS1 clean −0.3609 µs、BS32 clean 基本持平（+0.0155，尾部仍由接收/最终规约决定）。
- **Combine BS512**：全部走 packed（`packed_members=655360`、`raw_returns=0`），未启用 raw；QP 合并后 `first/rows25/rows50/rows75/last_post` = 30.0575 / 68.8866 / 95.1854 / 117.8433 / 145.7460 µs，较 R55（29.4074 / 62.3259 / 87.5289 / 106.7760 / 131.0817）整体后移（末笔 +14.66 µs）；四组 25% 行提交 69.0328 / 68.4458 / 68.8084 / 69.2596 µs，最大组差 **0.8138 µs**（R55 1.1238、R54 5.2787，均为 4 组口径），均衡进一步改善但整体供数晚于 R55。`model_idle_to_rows25_us=13.3961` 贴近 `model_idle_us=13.4034`（差 0.0073 µs，0.05% < 5%），说明 BS512 模型空闲几乎全部发生在 25% 行就绪之前，`model_idle_after_rows25_us=0.0073`。BS512 Combine +0.4117 µs 主要来自 prep/issue 变慢（prep_core 1141.5006→1382.7368、issue_core 547.0844→581.3895，codec 449.9644→367.7842），导致供数 25%/末笔后移。

| BS | Dispatch 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R55（Δ） | R54（Δ） | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|---:|
| 1 | 32.1136 | 31.462 | +0.6516 | FAIL | 31.1324 / 33.4072（2.2748） | 34.7276 | 32.8815（−0.7679） | 32.6620（−0.5484） | 32.8014（−0.6878） | 32.7777（−0.6641） |
| 32 | 41.9773 | 36.417 | +5.5603 | FAIL | 41.0030 / 43.0586（2.0556） | 44.9085 | 42.9366（−0.9593） | 43.1157（−1.1384） | 42.9283（−0.9510） | 43.2530（−1.2757） |
| 512 | 172.6108 | 203.713 | −31.1022 | **PASS** | 167.8010 / 176.9698（9.1688） | 181.9270 | 172.1641（+0.4467） | 172.4884（+0.1224） | 171.9900（+0.6208） | 172.4573（+0.1535） |

| BS | Combine 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R55（Δ） | R54（Δ） | R52 参考版（Δ） | R52 七项版（Δ） |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|---:|
| 1 | 33.9525 | 30.324 | +3.6285 | FAIL | 31.9632 / 36.0296（4.0664） | 41.1814 | 34.3134（−0.3609） | 34.0082（−0.0557） | 37.7048（−3.7523） | 45.8967（−11.9442） |
| 32 | 43.9301 | 39.341 | +4.5891 | FAIL | 42.9296 / 46.1602（3.2306） | 51.2099 | 43.9146（+0.0155） | 43.4018（+0.5283） | 43.8032（+0.1269） | 58.2165（−14.2864） |
| 512 | 193.9191 | 200.000 | −6.0809 | **PASS** | 190.0974 / 199.6762（9.5788） | 204.8637 | 193.5074（+0.4117） | 201.2590（−7.3399） | 246.4946（−52.5755） | 255.2666（−61.3475） |

- D+C 均值：BS1 66.0661 µs（R55 −1.1288，R54 −0.6041）、BS32 85.9073 µs（R55 −0.9440，R54 −0.6102）、BS512 366.5299 µs（R55 +0.8584，R54 −7.2175）；fastest/slowest 卡和：63.9330/68.2990、84.3236/88.2572、360.2596/373.1916。
- BS512 Combine clean 后五轮（5–9 轮）均值：194.137 / 193.948 / 194.239 / 193.900 / 193.372 µs；Dispatch：172.711 / 173.026 / 172.058 / 173.340 / 171.919 µs。BS1 Combine：33.770 / 33.878 / 33.928 / 34.051 / 34.136 µs，Dispatch：31.794 / 32.398 / 31.587 / 32.338 / 32.451 µs；BS32 Combine：43.855 / 44.132 / 43.975 / 43.766 / 43.923 µs，Dispatch：41.866 / 42.036 / 42.268 / 41.747 / 41.969 µs。
- 参考口径说明：R52 参考版/七项版取自协议背景表；R54/R55 数值取自两轮实测结果（同口径 clean 全卡均值）。构建设备为两台独立主机（ubx1 另含少量由 macOS xattr 导致的 `.git/objects/pack/._pack*.idx` 警告日志，不影响 HEAD、子模块、patch、wheel 与 9 份头文件校验）。

## Dispatch 分项

配置与构造（每卡每轮均值，全 32 卡/160 卡轮一致，`explicit_roce_quiets=0`）：BS1 激活 QP 1 / 目录 QP 1 / 每卡跨机 WRITE 2 / 跨机字节 5120 / `stripe_ticket_bytes=0` / `local_route_bytes=704` / `quantized_rows=1`；BS32 激活 QP 8 / 目录 QP 1 / 每卡 9 / 148,992 B / `stripe_ticket_bytes=0` / `local_route_bytes=6656` / `quantized_rows=32`；BS512 激活 QP 8 / 目录 QP 0 / 每卡 48 / 2,386,176 B / `stripe_ticket_bytes=256` / `local_route_bytes=0` / `quantized_rows=512`（与 R55 构造完全相同）。

全卡均值（每卡每轮先取该阶段最晚观测再对 160 卡轮平均，单位 µs；两列为 R56 / R55（Δ），R56−R54 仅列 R55 报告中同口径值）：

| BS | 指标 | R56 | R55 | Δ R56−R55 | R54（参考） |
|---:|---|---:|---:|---:|---:|
| 1 | route_first_post | 4.6555 | 4.6817 | −0.0262 | — |
| 1 | paired_route_seen | 18.7404 | 18.7389 | +0.0015 | 18.8513 |
| 1 | pair_count_forward | 19.0481 | 19.0724 | −0.0243 | — |
| 1 | receive_count_end | 24.3270 | 24.2531 | +0.0739 | — |
| 1 | prefix_join_end | 24.3331 | 24.2592 | +0.0739 | — |
| 1 | prefix_loaded | 27.5411 | 27.3165 | +0.2246 | — |
| 1 | tasks_built | 27.8697 | 27.6998 | +0.1699 | — |
| 1 | prefix_ready | 26.8697 | 26.5165 | +0.3532 | 26.5262 |
| 1 | direct_fanout_end | 24.5509 | 26.0345 | −1.4836 | — |
| 1 | rx_last_output | 31.0523 | 30.9766 | +0.0757 | 31.7796 |
| 1 | end | 31.8020 | 31.6563 | +0.1457 | — |
| 1 | fold_issue_max | 1.0700 | 1.0900 | −0.0200 | — |
| 32 | route_first_post | 4.9573 | 4.9702 | −0.0129 | — |
| 32 | paired_route_seen | 19.6953 | 19.6695 | +0.0258 | — |
| 32 | pair_count_forward | 19.9624 | 19.9996 | −0.0372 | — |
| 32 | receive_count_end | 24.8508 | 24.7854 | +0.0654 | — |
| 32 | prefix_join_end | 24.8571 | 24.7915 | +0.0656 | — |
| 32 | prefix_loaded | 28.5190 | 27.7790 | +0.7400 | — |
| 32 | tasks_built | 29.4149 | 28.6475 | +0.7674 | — |
| 32 | prefix_ready | 27.6586 | 27.1564 | +0.5022 | 26.4245 |
| 32 | direct_fanout_end | 32.5926 | 35.5924 | −2.9998 | — |
| 32 | rx_last_output | 41.1737 | 41.1413 | +0.0324 | 41.2601 |
| 32 | end | 41.9849 | 41.9325 | +0.0524 | — |
| 32 | fold_issue_max | 2.3633 | 1.0193 | +1.3440 | — |
| 512 | route_first_post | 11.3534 | 11.5920 | −0.2386 | — |
| 512 | paired_route_seen | 28.7379 | 27.8392 | +0.8987 | — |
| 512 | pair_count_forward | 28.9620 | 28.1586 | +0.8034 | — |
| 512 | receive_count_end | 34.5204 | 34.2263 | +0.2941 | — |
| 512 | prefix_loaded | 38.1584 | 37.2303 | +0.9281 | — |
| 512 | tasks_built | 39.4050 | 38.3956 | +1.0094 | — |
| 512 | prefix_ready | 37.2911 | 36.6069 | +0.6842 | — |
| 512 | rx_last_output | 164.1447 | 164.3693 | −0.2246 | 165.1518 |
| 512 | end | 178.9441 | 178.0231 | +0.9210 | — |
| 512 | fold_issue_max | 0.9227 | 0.8697 | +0.0530 | — |
| 512 | paired_first_arrive | 32.9765 | 33.3251 | −0.3486 | 33.5777 |
| 512 | paired_last_arrive | 137.6999 | 136.1453 | +1.5546 | 136.9802 |
| 512 | rdma phase0/1/2 post | 14.7349 / 17.6458 / 19.6230 | 14.3642 / 17.7370 / 19.7481 | +0.37 / −0.09 / −0.13 | — |

BS512 跨机三段 `rdma_phase0/1/2_post` 为 14.7349 / 17.6458 / 19.6230 µs（R55 14.3642 / 17.7370 / 19.7481），`paired_first/last_arrive` 32.9765/137.6999 µs；`direct_fanout_end` 在 BS512 无直通阶段（空值）。量化结果与恢复正确性由 `dispatch_result.json`（3/3 passed）覆盖。

### BS32 短条带提前转发

- 8 个同号卡条带核（0–7 核）保持；20 个跨机展开核中 8–15 号为短条带打点核。160 个卡轮**全部**触发提前转发（无整条带直达即 0 行的情况）：`prefix_fanout_rows` 分布 2:4 / 4:9 / 6:34 / 8:38 / 10:36 / 12:27 / 14:10 / 16:2（范围 2–16，均值 8.8，R55 均值 8.3125、2–14）；`prefix_fanout_lanes` 1–8（均值 4.4，R55 4.1562）；`prefix_fanout_first_us=24.5359`、`prefix_fanout_last_us=29.5669`（R55 23.7824/29.2480）。每行只读一次、目录/折叠计划/跨机 WRITE 数不变（`paired_wqes=72`、`quantized_rows=513`、`stripe_ticket_bytes=102400` 与 R55 相同）。
- 1280 个 8–15 号核轮中 704 个提前（55.0%，R55 665），均为 2 行；576 个未提前。提前核分布：core8 98、9 60、10 102、11 112、12 83、13 105、14 64、15 80。对照 R55 报告提前核 665、未提前 615。
- 提前核 vs 未提前核（8–15 号核均值，µs）：提前核 `paired_stripe_arrive=27.9635`、`direct_fanout_end=29.2837`（R55 33.8447）、`end=38.0109`（R55 38.3237）；未提前核 `paired_stripe_arrive=26.0889`（R55 26.1351）、`direct_fanout_end=29.9647`（R55 31.2660）、`end=36.8745`（R55 37.2302）。提前核 `paired_stripe_arrive` 晚于未提前核属预期（处理前半段后才观测尾部）；整体 `end` 提前/未提前核均较 R55 小幅提前，但最晚卡轮的尾部由其他展开/接收核决定（`fold_issue_max` 2.3633 成为新的尾部峰值）。

### BS1 内联前缀（本轮 R56 新增焦点）

- `dispatch_tail.csv` 的 `inline_prefix_rows` 在 BS1 全部 160 卡轮 = **8**（BS32/BS512 全部 160 卡轮 = 0，符合预期，BS512 无内联前缀）。
- `dispatch_cores.csv` 中非零核为 **28–35 号 8 个接收核**，每核每轮 1 行（`inline_prefix_rows=1`，共 1280 核轮 = 8 核 × 160 卡轮），其他核均为 0；每卡轮最晚输出接收核 160/160 命中内联前缀。
- 内联前缀核（28–35）均值：`prefix_ready=26.5145`、`prefix_loaded=27.0231`、`tasks_built=27.3839`、`receive_buffers_ready=27.4088`、`rx_last_ready=28.5209`、`rx_last_output=30.7079`。全卡最晚接收核 `rx_last_output=31.0523`（R55 30.9766），`receive_buffers_ready=27.4410`、`first_packet_ready=29.1183`、`rx_last_ready=29.1183`、轮询累计 1.3214、消费累计 1.9073。
- 与 R55 一致，BS1 打点尾部未因内联前缀提前而缩短（`prefix_ready +0.35`、`rx_last_output +0.08`、`end +0.15`），但 clean 均值 32.1136 vs R55 32.8815（−0.7679）、vs R54 32.6620（−0.5484）出现改善；两者方向不一致，属于本轮需要复测确认的点，不能仅凭单轮认定内联前缀缩短了最晚输出。

### 接收核分工与尾部等待（每卡每轮选 `rx_last_output_us` 最晚接收核）

| BS | rx_last_output | buffers_ready | first_packet_ready | rx_last_ready | 轮询累计 | 消费累计 | 最晚核直方图（28–55 核） |
|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 31.0523 | 27.4410 | 29.1183 | 29.1183 | 1.3214 | 1.9073 | 全部落在 28–35：17/19/23/18/21/23/12/27 |
| 32 | 41.1737 | 29.0952 | 30.5139 | 40.4775 | 6.3328 | 5.3464 | 52–55: **7/10/6/8**（R55 7/7/4/6）；其余 28–51 为 1–11 |
| 512 | 164.1447 | 39.0297 | 42.5215 | 162.4166 | 69.1728 | 54.8613 | 52–55: **6/7/8/4**（R55 2/5/7/3）；其余 28–51 为 1–14 |

BS32：计数就绪（`receive_count_end 24.8508`/`prefix_ready 27.6586`）到最晚输出 41.1737 仍有约 13.5 µs 尾部（轮询 6.3328 + 消费 5.3464），与 R55（27.1564 → 41.1413）几乎相同；提前转发加速了展开侧（`direct_fanout_end −3.00`），但最晚输出接收核未受益。

### 四来源 fold、同目标多专家展开与输出行数

- 960 卡轮（3 BS × 160 卡轮 × 2 算子：每 `(rank, iteration)` 对 4 个来源 × 5 个选中迭代）全部通过四来源长度/路由/FP32 权重/量化/零系数恢复/真实输出比对，见 `result.json`（`dispatch` 3/3 passed，`combine` 3/3 passed，`dispatch_input=dispatch`）。
- 每轮每卡输出行数核对：全卡 160 卡轮 × dispatch+combine，`rx_last_ready` 与 `rx_last_output` 完整非空；`quantized_rows` = BS（1 / 32 / 512）；同目标多专家展开、四来源 fold 与输出行数比对由 `dispatch_result.json`、`result.json`（3/3 passed）逐卡验收通过（口径与 R54/R55 相同）。

## Combine 分项

以下均为 clean/stages 之外的独立打点观测（µs，全 32 卡 160 卡轮均值），仅用于定位，不参与验收判定；`explicit_roce_quiets=0`，逐卡 `member_rows`/`raw_members`/`packed_members` 核对通过。

### BS1 与 BS32：短输入 raw 回传

| BS | 指标 | R56 | R55 | Δ R56−R55 |
|---:|---|---:|---:|---:|
| 1 | first_local_fold | 8.8733 | 8.9626 | −0.0893 |
| 1 | local_first_submit / remote_last_submit | 6.4007 / 6.4762 | 6.1689 / 6.2434 | +0.2318 / +0.2328 |
| 1 | first_return / last_return | 19.0022 / 19.0107 | 20.8951 / 20.9088 | −1.8929 / −1.8981 |
| 1 | last_observed | 32.1851 | 33.8194 | −1.6343 |
| 1 | final_first / final_last | 32.9482 / 32.9578 | 34.4924 / 34.5025 | −1.5442 / −1.5447 |
| 1 | output_done / end | 33.3548 / 33.5135 | 34.7152 / 35.0306 | −1.3604 / −1.5171 |
| 1 | gather_member_poll_max | 1.7481 | 1.9781 | −0.2300 |
| 32 | first_local_fold | 20.4829 | 18.8215 | +1.6614 |
| 32 | local_first_submit / remote_last_submit | 7.4329 / 8.3293 | 9.0248 / 11.6124 | −1.5919 / −3.2831 |
| 32 | first_return / last_return | 19.2293 / 24.7256 | 20.5060 / 25.3316 | −1.2767 / −0.6060 |
| 32 | last_observed | 42.1181 | 42.9299 | −0.8118 |
| 32 | final_first / final_last | 42.8080 / 42.8179 | 43.5740 / 43.5845 | −0.7660 / −0.7666 |
| 32 | output_done / end | 43.0231 / 43.3345 | 43.8200 / 44.1536 | −0.7969 / −0.8191 |
| 32 | gather_member_poll_max | 7.6612 | 6.8932 | +0.7680 |

- **raw 直通核对**（逐卡 core 合计，`combine_cores.csv`）：BS1 `raw_members=1280`、`packed_members=0`、`raw_returns=160`、`packed_returns=0`；BS32 `raw_members=40960`、`packed_members=0`、`raw_returns=385`、`packed_returns=4730`（合计 5115 笔回传）；BS512 `raw_members=0`、`packed_members=655360`、`raw_returns=0`、`packed_returns=81790`。短输入行直接作为满宽行回传、不经 SIMT 压缩：BS1 全部成员行走 raw，BS32 385/5115 笔回传走 raw（其余 4730 笔 packed）。逐卡所有发送核 `member_rows` 之和 = 真实有效专家行数（BS1 1280、BS32 40960、BS512 655360，均通过 checks）。
- **短输入统计流**：`short_inputs` BS1 均值 11.3375、BS32 均值 538.775；`short_forwarded=0`、`short_prefetches=0`（BS1/BS32/BS512 全部为 0）；`short_owner_ready_us` BS1 14.2271 / BS32 14.0459；`short_half_ready_us` BS1 14.1048 / BS32 16.0619（BS512 为空）。BS1/BS32 本轮 raw 回传字节同比增加：`return_bytes` BS1 8704（R55 6144，+41.7%）、BS32 202576（R55 196416，+3.1%），但去掉打包后 BS1 首末回传与末观测均提前约 1.5–1.9 µs、BS32 首末回传提前 0.6–1.3 µs；BS32 `last_observed/end` 提前约 0.8 µs 但 clean 仅持平（+0.0155），BS1 clean −0.3609 µs。
- **双行融合比例**（`2 × fused_pairs / (2 × fused_pairs + single_inputs)`）：BS1 R56 0.5013（2.5063 / 4.9875；R55 0.5100）；BS32 R56 0.5757（94.5687 / 139.3938；R55 0.6011）；BS512 R56 0.8087（2123.1813 / 1004.3875；R55 0.7985）。单成员透传除外；双行计算不合并 WQE。

### BS512：跨机成员分波与尾部

- QP 合并供数（`roce_supply.csv`，全 32 卡 160 卡轮均值，µs）：

| 指标 | R56 | R55 | Δ |
|---|---:|---:|---:|
| 首笔 `first_post_us` | 30.0575 | 29.4074 | +0.6501 |
| 25% 行 `rows25_post_us` | 68.8866 | 62.3259 | +6.5607 |
| 50% 行 `rows50_post_us` | 95.1854 | 87.5289 | +7.6565 |
| 75% 行 `rows75_post_us` | 117.8433 | 106.7760 | +11.0673 |
| 末笔 `last_post_us` | 145.7460 | 131.0817 | +14.6643 |
| `max_card_post_gap_us` | 33.7154 | 29.9897 | +3.7257 |
| `model_idle_us` | 13.4034 | 10.6629 | +2.7405 |
| `model_idle_to_rows25_us` | 13.3961 | — | 占 `model_idle` 99.95% |
| `model_idle_after_rows25_us` | 0.0073 | — | 0.05% |

`model_idle_to_rows25_us` 与 `model_idle_us` 差值 0.0073 µs（<5% 要求满足），说明 BS512 本轮模型空闲几乎全部发生在 25% 行就绪之前，25% 行之后供给几乎无阻塞；但 25% 行绝对时刻比 R55 晚 6.56 µs、末笔晚 14.66 µs，是 Combine 相对 R55 +0.41 µs 的主因（prep_core 1141.5006→1382.7368、issue_core 547.0844→581.3895、codec_stall_core 449.9644→367.7842；按有效行归一 prepare/issue 2.7050/1.1373 µs，R55 2.2331/1.0702、R54 同口径 2.2836/1.0744）。

- 四组 25% 行提交时刻（按机内 rank 号 0–3 / 4–7 / 8–11 / 12–15 分组，各 8 卡 × 5 迭代均值）：**69.0328 / 68.4458 / 68.8084 / 69.2596 µs**，最大组差 **0.8138 µs**（全卡均值 68.8866）。对照：R55 四组 62.3174 / 61.6212 / 62.6199 / 62.7450，最大组差 1.1238；R54 分组均值 65.2746 / 60.3968 / 65.2849 / 60.2770，最大组差 5.2787；历史 R52 七项版/独立参考版最大组差 4.14 / 57.70 µs。本轮组间均衡继续改善，但整核净收益为负（+0.4117 µs），按协议不以组间差缩小单独判定成功。
- BS512 回传与末输出（全卡每卡每轮最晚值）：`first_return 30.4532`（R55 29.8361）、`last_return 145.8280`（R55 131.1873）、`last_observed 193.6070`（R55 193.8485）、`final_first_token 177.7653`（R55 182.0273）、`final_last_token 194.4039`（R55 194.7791）、`output_done 194.6591`（R55 195.1846）、`end 197.0163`（R55 198.6881）；`gather_member_poll_max 21.3893`（R55 31.2763）、`gather_half_tail 168.9917`（R55 161.9026）、`max_post_gap 33.7154`（R55 29.9897）。
- **最忙发送核**（每卡每轮取 `end_us` 最晚核再平均；160 卡轮中 116 次为 31 号 remote_reduce 核，其余为 38/43/55/52 等 scatter 核）：`end=197.0163`、`push_end_us=149.5662`、`remote_member_last_submit_us=75.6330`、`local_member_first_submit_us=76.5052`、`local_half_begin_us=139.8486`、`local_half_end_us=163.3890`、`final_first_token_us=172.0959`、`final_last_token_us=194.1998`、`output_done_us=194.4820`、`remote_ready_last_us=193.3115`；对应 R55 同口径：`push_end 155.1378`、`remote_member_last_submit 76.9307`、`local_member_first_submit 77.8157`、`local_half_begin/end 150.7840/174.5827`、`final_last 194.5303`、`output_done 194.9670`、`end 198.6881`。作为对比，scatter 核内最忙（`end=191.3329`，push_end 141.7337、local_half_end 169.0628、output_done 187.9613，最频繁核 38 号 21 次、55 号 19 次），remote_reduce 核内最忙（`end=196.3260`，local_half_end 160.8772、final_last 193.8483、output_done 194.0951，31 号核 137 次）。注：`combine_cores.csv` 中 `member_ready_first/last_us` 与 `gather_member_ready_us`/`gather_half_ready_us` 列在本轮构建中为空（未填充），对应尾部信息以 `combine_tail.csv` 的 `gather_member_poll_max_us=21.3893`、`gather_half_tail_us=168.9917` 与 core 的 `remote_ready_last_us=193.3115`、`final_first_token_us`、`output_done_us` 为准。
- 角色计数：每卡 24 个 scatter（发送）核 + 32 个 remote_reduce 核（每卡 56 核）；scatter 核 `member_rows` 合计 = 655,360，remote_reduce 核 `packed_returns` 合计 = 81,790，与 `return_wqes=511.1875`×160 及 `return_qps=32` 一致，`posts_after_prefetch` 每卡不超过 `return_wqes - return_qps`（checks 通过）。回传仍为一条同号卡 WRITE 回传一个 token，三槽流水跨波连续，未增加搬运/通知/WQE。

## 正确性、证据与回传

- 正确性：BS1 / BS32 / BS512 均 **3/3 passed**，`combine_input=dispatch`（真实串联），无 `admission.csv`（无失败项）；`result.json`、`dispatch_result.json`、`combine_result.json` 与逐卡 `progress_rank_000..031.jsonl`（含 dispatch/combine 各阶段进度）均已归档；无超时、无 JIT/通信异常、无失败快照需要回传。
- 证据计数：384 份 clock_alignment、384 份 cache、192 份 stages（3 BS × 2 算子 × 32 卡 clean+stages 分层）、384 份 replay_00 元数据、32 份 `loaded_rank_000..031.json`，`evidence_ranks.tar.gz` 共 1376 个文件（含 32 份 loaded_rank），`checks_r56.txt` 170/170 OK（含 BS32 短条带提前核一致性、BS1 内联前缀 1280 核轮/最晚核 160/160、raw/packed 守恒、`posts_after_prefetch` 上限、fold/输出与时钟校验）。
- 两端 runner 退出码：node0 `0`、node1 `0`（`exits_node0.txt`、`exits_node1.txt`）；工程耗时日志见归档 `logs/`（构建 `r56_build_node{0,1}.log.gz`、`r56_shmem_build_node{0,1}.log.gz`、`r56_wheel_node{0,1}.log.gz`、运行 `r56_run_node{0,1}_ep32-short-overlap-r56-20261230T1358Z.log.gz`、锁持有日志 `lock_holder_node{0,1}.txt`，均已脱敏：IP 以 `<IP>` 替代、无 token/凭据）。
- 构建/运行脚本：归档含 `r56_build_node.sh`、`r56_run_node.sh`、`environment.json`、`analysis_r56.txt`、`SHA256SUMS`（覆盖归档内全部文件，除自身外逐项校验 OK）。
- 供数定位：归档根 `summary.json` / `cases.json` 确认 `world_size=32`、`experts=640`、每卡 20 个专家、`H=4096 topk=8 cap=512 seed=0 route=normal`；各 BS 的 `combine_result.json` / `result.json` 给出 `correctness=passed`、`operator_status={dispatch:passed, combine:passed}`、`combine_input=dispatch`（`dispatch_result.json` 保留单算子阶段记录），无错误项。
- CSV：`r56_summary.csv`、`summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`roce_posts.csv.gz`、`roce_supply.csv.gz` 保留原始数值（gzip 统一 LF 后再计算 SHA256，SHA256SUMS 以 Git 实际跟踪内容复核）。

## 通信前提与验证范围

- 保持 HNS 1825、SHMEM NBI PUT、双 bank、固定 normal 路由、同流同序回放与测项之间既有的全卡输出验收；固定三档输入的每对同号卡双向贡献均满足。逐帧尾标与 payload 同帧可见性由既有校验通过；`dispatch_tail.csv` 与 `combine_tail.csv` 的 `explicit_roce_quiets` 全 0。
- 本次不覆盖任意单向流量、跨轮路由突变、异步多流、异常退出或未完成时释放源区；`combine_input=isolated` 路径未触发。
- grid-lock 参考保留物：两机仍保留 `/data00/zyq/ep32-grid-ref-20261230T1525.tgz`（仅含源码与 profiling 元数据，无二进制静态对象），元数据与 R55 报告一致（`operator_commit=3799bc683c5c2c8f4864a3f8d6d805d5f4c2716b`、`package_id=7d841db4c8ec2e91202ab3fd58d6c1f279d866ccc24ae44cca28cabf93f7e1fb`、`runner_commit=21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`）；各 BS 的 Combine 静态对象 SHA 与 tiling key 在保留物中缺失，无法逐 BS 等价比对，未重跑参考实验。
- 未对 R53fix（`10896def`）做构建/测试/归档；未改动共享 venv 与锁文件；测试使用本轮新建独立 JIT 目录与全新 `MASTER_PORT=49321` / `DEEPEP_SHMEM_ENDPOINT`。

## 与 R54/R55 逐项对照摘要（同口径）

- Dispatch 目标余量：BS1 +0.6516（R55 未列差值时按同目标 R55 余量 1.4195，改善 0.7679）；BS32 +5.5603（R55 6.5196，改善 0.9593）；BS512 −31.1022（仍达标）。
- Combine 目标余量：BS1 +3.6285；BS32 +4.5891；BS512 −6.0809（仍达标）。
- 相对 R55 的变化归因（基于打点与 CSV，非猜测）：Dispatch BS1/BS32 clean 分别 −0.77/−0.96 µs，但 stages 与打点尾部均未同步下降（+0.19 / +0.08 µs 与 +0.15 / +0.05 µs），需后续复测确认稳定性；Combine BS1 −0.36 µs 对应 raw 回传使首末回传/末观测提前 1.5–1.9 µs，BS32 打点尾部提前约 0.8 µs 但 clean 持平；BS512 Combine +0.41 µs 对应 prep/issue 变慢、25% 行与末笔供数后移（25% +6.56、末笔 +14.66 µs），组间均衡更好（最大组差 0.8138 µs）但无整核净收益。

## 局限与后续

1. BS1 Dispatch 32.11 µs 目标差距 0.65 µs，BS1 Combine 33.95 µs 目标差距 3.63 µs；BS32 Dispatch 41.98 µs 差距 5.56 µs，BS32 Combine 43.93 µs 差距 4.59 µs。R56 的短条带提前转发与短输入 raw 回传改善了部分打点指标，但尚未转化为 BS1/BS32 全卡达标。
2. BS1 内联前缀与 BS32 提前转发在打点尾部未体现净收益（BS1 `prefix_ready +0.35`、BS32 `prefix_loaded/tasks_built +0.74/+0.77`、`fold_issue_max +1.34`），建议下一轮优先定位 BS1 最晚接收核（28–35）的尾部等待与 BS32 展开尾部（`fold_issue_max`）来源。
3. BS512 Combine 保持达标但相对 R55 回退 0.41 µs；`model_idle_to_rows25_us≈model_idle_us` 表明 25% 行就绪前的模型空闲仍是主要可压缩区间，prep/issue 每行耗时上升需在下一轮核对。
4. 参考对照中 grid-lock 静态对象/tiling key 仍缺失，仅能对比观测数值；如需定位与 grid-lock 的差异需补齐其二进制/编译配置凭证。
