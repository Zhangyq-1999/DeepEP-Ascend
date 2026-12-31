# RESULT EP32 R64 — Short Launch（短批量启动与等长三段传输）

- 协议: `agent1/ep32-short-launch-r64`（编号 R64，[PROTOCOL_EP32_SHORT_LAUNCH_R64.md](PROTOCOL_EP32_SHORT_LAUNCH_R64.md)）
- Agent: agent1
- 仓库: `Zhangyq-1999/DeepEP-Ascend`
- 被测提交: `1a6786b24ebc743db787f8119d449c363aaed0f5`（协议分支 `agent1/ep32-short-launch-r64`；父提交 R63fix `8367fe6c06f743a849f600f852ef5256b98c3dca`；PR #117 基线 `621167b`）
- 运行: ubx1 node0 16×Ascend 950 + ubx2 node1 16×Ascend 950 = EP32（32 ranks），容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行标识: `ep32-short-launch-r64-20261231T0210Z`，run_id `12310207_u5z3darc`；节点启动 2026-12-31 10:06:23 (+08:00)，node0 完成 10:16:09、node1 完成 10:16:09，runner 退出码均为 0
- 归档: `tests/ubx/results/ep32-short-launch-r64/1a6786b24ebc743db787f8119d449c363aaed0f5/udma/12310207_u5z3darc/`
- 配置: H4096/E640/K8/容量 512、normal seed 0、BF16 输入、Shared Smooth INT8 Dispatch、BF16 专家输出与 Combine；BS=[1,32,512]，warmup 5 / iterations 10 / 取后 5 轮，静态图回放、clean + stages，combine_input=dispatch（真实串联）
- 命令: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`；构建脚本 `r64_build_node.sh`（`build_shmem.py --rebuild` + 隔离 wheel），运行脚本 `r64_run_node.sh`；MASTER_PORT 58371，SHMEM endpoint 58372；未传 `--boundary`，`dispatch_boundary.csv` 未生成（不阻塞三档回传）
- 环境: CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，每机独立隔离安装与 JIT 缓存 `ep32-r64-tmp/<tag>/node{0,1}`；源码 `1a6786b2...`，子模块 shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`，EP16 UDMA patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 构建产物: 两机各自独立构建的 wheel sha256 node0 `de0618e8a47446668dca26eee700e035335a5d72d5f37da965e5b7584785eed9`、node1 `05b4b1bb40548219127ed6d8d54cf4cd34ce3c42713d15a35ba942e775476b05`；两机重建 libshmem.so 与实际映射 `.libs/libshmem.so` 一致 `0ed47844c823c60e3564c34cd8cd61c38cc484dd47fd848842835b2cb18cc090`；9 份启动/JIT 头文件哈希 32 卡一致；SPOT cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`
- 设备锁: 两机宿主机分别对 `/data01/tiger/ep32.device.lock` 持排他 flock；node0 10:06:06 进入、node1 10:06:07 进入，10:06:10/11 双机持锁后 10:06:23 启动（同时启动），node0/node1 均于 10:16:18/10:16:20 释放；锁文件 inode 前后未变化（node0 `66309:173015098`、node1 `66307:159913091`）。启动前确认两机 16/16 NPU 空闲、无测试进程；外部 PR117 H3840 sweep 已于 10:01:44 释放同一把锁
- 正确性: 3/3 点 PASS（dispatch / combine operator_status 均 `passed`，combine_input=`dispatch`，errors 为空，32 rank 全部通过）；等待 10/10 验证；时钟对齐 384/384、replay 384/384、stages 192/192、接收核四来源 fold 检查 960/960
- 自动检查: `checks_r64.txt` **133/133 OK, fails=0**
- 关键事实（folded Combine JIT）: **命中**（与 R63fix 相同 folded 入口，模板 `CombinePut<8, 4096, 8, 640, 221184, false, true, true|false>`，两机 4/4 变体带 `#define DEEPEP_EP32_FOLDED 1`，协议核对脚本两机 rc=0；不作为独立专用入口测量）

## 1. 验收结果（clean，µs；严格低于目标）
| BS | 算子 | clean | fastest | slowest | spread | target | margin | 判定 | vs R63fix | 变化 | stages |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 1 | dispatch | 32.1133 | 30.8236 | 33.3074 | 2.4838 | 31.462 | +0.6513 | FAIL | +0.2077 | +0.65% | 33.9118 |
| 1 | combine | 31.1279 | 29.1024 | 32.7664 | 3.6640 | 30.324 | +0.8039 | FAIL | +0.3950 | +1.29% | 38.1309 |
| 32 | dispatch | 40.2264 | 39.1440 | 40.9470 | 1.8030 | 36.417 | +3.8094 | FAIL | +0.5291 | +1.33% | 42.1671 |
| 32 | combine | 39.8511 | 38.8408 | 41.0486 | 2.2078 | 39.341 | +0.5101 | FAIL | +0.1677 | +0.42% | 47.1488 |
| 512 | dispatch | 172.0692 | 169.4024 | 176.6772 | 7.2748 | 203.713 | -31.6438 | PASS | -0.5590 | -0.32% | 181.6047 |
| 512 | combine | 190.2666 | 185.6698 | 195.1460 | 9.4762 | 200.000 | -9.7334 | PASS | +0.4300 | +0.23% | 199.9260 |

- 达标 2/6（BS512 dispatch / combine）。BS1 dispatch/combine 分别差 +0.6513/+0.8039 µs，BS32 分别差 +3.8094/+0.5101 µs。
- 相对 R63fix（clean，µs，R63fix D/C = BS1 31.9056/30.7329、BS32 39.6973/39.6834、BS512 172.6282/189.8366）：dispatch +0.2077/+0.5291/-0.5590，combine +0.3950/+0.1677/+0.4300；short-launch 未带来小 BS 收益，BS512 dispatch 小幅改善，combine BS512 略慢。
- 相对 R61（D/C = BS1 32.1859/34.1298、BS32 39.6805/44.1775、BS512 172.9938/194.1596）：dispatch -0.0726/+0.5459/-0.9246，combine -3.0019/-4.3264/-3.8930。
- 表中 clean/stages 为全 32 卡后五轮均值；fastest/slowest/spread 为后五轮全 32 卡均值的最快/最慢卡差；clean 与 stages 分开报告，stages 不参与达标判定。

## 2. 真实 D+C 连跑（clean，µs；同档两项真实串联且精度均通过）
| BS | dispatch | combine | D+C | fastest | slowest | target | margin | vs R63fix |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.1133 | 31.1279 | 63.2412 | 59.9260 | 65.5028 | 61.786 | +1.4552 | +0.6027 |
| 32 | 40.2264 | 39.8511 | 80.0774 | 78.5614 | 81.5416 | 75.758 | +4.3194 | +0.6967 |
| 512 | 172.0692 | 190.2666 | 362.3357 | 356.6940 | 368.1512 | 403.713 | -41.3773 | -0.1291 |

- 来源 `dc_total.csv`，未用合计抵消单项退化；仅 BS512 D+C 达标。

## 3. R64 专项观测（短启动、suffix prefetch、等长三段传输、folded JIT）

### 3.1 Combine `suffix_prefetches` 与 `incremental_steps`
| BS | suffix_prefetches core_sum | nz core rows | card-iters nz | remote_reduce / scatter | incremental_steps core_sum | nz core rows | incremental nz card-iters | incremental by role |
|---:|---:|---:|---:|---|---:|---:|---:|---|
| 1 | 545 | 346 | 160/160 | 160 / 385 | 545 | 346 | 160/160 | 160 / 385 |
| 32 | 9675 | 6231 | 160/160 | 6452 / 3223 | 13432 | 7106 | 160/160 | 10090 / 3342 |
| 512 | **0** | 0 | 0/160 | 0 / 0 | 49390 | 6592 | 160/160 | 46566 / 2824 |

- 等长 BS512 `suffix_prefetches` 在 tail 与逐核合计均为 0，符合协议预期；BS1/BS32 全部 160 卡-轮均触发后缀预读；逐核 `incremental_steps >= suffix_prefetches` 0 反例。注意 `suffix_prefetches` 统计发起预读次数，不是命中次数。逐核数据见 `combine_cores.csv.gz`，逐卡汇总见 `combine_pair_timeline.csv`。

### 3.2 Dispatch fold / 量化 / 路由与三段传输
- `fold_issue_max_us` mean/max：BS1 0.682/0.841、BS32 0.748/1.130、BS512 0.932/1.609 µs（160/160 行均有值）。
- `quantized_rows` = 1 / 32 / 512；`active_qps` = 1 / 8 / 8；`directory_qps` = 1 / 1 / 0；`local_route_bytes` = 704 / 8192 / 0；`paired_wqes`（BS512 48）、`paired_wire_bytes`（5120/148992/2386176）、`stripe_ticket_bytes`（BS512 256）与 R63fix 一致。
- BS512 三段传输保留：`rdma_phase0/1/2_post_us` mean（max）= 14.377 (15.522) / 17.319 (18.865) / 19.308 (20.711) µs，160/160 行存在且逐行 Phase0≤Phase1≤Phase2；BS1/BS32 无三段 Phase（0/160 行）。`inline_prefix_rows` BS1 8.0、BS32 0.0；`prefix_fanout_rows` BS32 8.6、BS1/BS512 0.0。

### 3.3 Folded Combine JIT 核对
- 两机各 2 个 `combine_put.*` 变体（4/4），`kernel.asc` 均含 `#define DEEPEP_EP32_FOLDED 1`；模板实例 `CombinePut<8, 4096, 8, 640, 221184, false, true, false|true>`；协议核对脚本 rc=0（node0/node1）。
- 静态体积（两机一致）：profile=false（clean）`kernel.o` 55616 B / `.text` 46960 B；profile=true（stages）`kernel.o` 69184 B / `.text` 60528 B；kernel.asc sha256 分别为 `fbc9b9ef...` / `4c90773b...`。详情见 `folded_check.txt`、`folded_jit/`、`jitcheck_node0.txt`、`jitcheck_node1.txt`。

## 4. Dispatch 接收核时间线与 tail
每 BS 160 个 (rank, iteration) 卡-轮（iterations 5..9）；对接收核取该卡-轮最晚值后统计。完整 480 行见 `dispatch_receive_timeline.csv`，逐核 32×5×56 行见 `dispatch_cores.csv.gz`，逐卡-轮字段见 `dispatch_tail.csv`。

| 指标 (µs)，mean (max) | BS1 R64 | BS1 R63fix | BS32 R64 | BS32 R63fix | BS512 R64 | BS512 R63fix |
|---|---:|---:|---:|---:|---:|---:|
| Count 结束 | 24.053 (26.936) | 23.989 (27.285) | 24.657 (27.815) | 24.622 (26.511) | 33.774 (41.611) | 34.704 (40.281) |
| 任务就绪 tasks_ready | 27.699 (31.318) | 27.539 (30.627) | 29.310 (33.424) | 29.505 (32.184) | 38.646 (46.324) | 39.731 (45.185) |
| 首批到达（BS1/32 recv 核；BS512 paired） | 27.975 | 28.053 | 32.693 | 33.036 | 32.326 | 33.216 |
| 末次到达（同上口径） | 28.725 | 28.689 | 37.779 | 37.710 | 137.445 | 137.244 |
| 末次写出 rx_last_output | 30.061 (33.359) | 30.879 (33.840) | 38.427 (43.367) | 38.413 (40.768) | 162.617 (166.976) | 164.704 (174.586) |
| 扇出核结束 fanout_end | 24.461 (27.538) | 24.521 (27.731) | 30.900 (33.111) | 31.116 (32.588) | n/a | n/a |
| 该卡 end | 31.007 (34.344) | 31.624 (34.415) | 39.181 (43.891) | 39.147 (42.303) | 178.637 (188.721) | 179.359 (185.741) |

注：R63fix 列来自上一轮报告 F4（BS512 paired first/last 为 33.216/137.244，max 145.244）；BS512 无 fanout 结束列。
- 逐卡轮询/消费核时间（多核求和，**非墙钟可加值**；mean/max）：BS1 poll 5.756/14.803、consume 12.663/15.235；BS32 poll 69.841/97.226、consume 118.702/140.271；BS512 poll 1873.381/1956.081、consume 1405.648/1423.604；poll+consume/窗口比 BS1 59.449%、BS32 481.557%、BS512 1836.031%。
- 最晚收尾核 `last_core` 计数（160 卡-轮）：BS1 `{'8':8,'33':21,'34':23,'35':24,'36':16,'37':17,'38':11,'39':17,'40':23}`；BS32 分布跨 core 8–55（`{'8':12,'9':2,'10':4,'11':9,'13':9,'15':3,'29':4,...}`，完整见 `detail_r64.txt`）；BS512 跨 core 0–23（`{'0':34,'1':16,'2':2,'3':11,'4':9,'5':3,'6':7,'7':17,'9':1,'15':3,'16':1,'17':1,'18':1,'19':2,'20':1,'21':2,'22':13,'23':36}`）。
- 不变量：raw/packed 行数与 R63fix 完全一致（BS1 1280/0/160/0；BS32 40960/0/385/4730；BS512 0/655360/0/81790），`reuse_ticks_us` 全 0；`explicit_roce_quiets=0`；tail 链与接收核链（`recv_count_end <= prefix_join_end <= prefix_ready <= prefix_loaded <= tasks_built <= rx_last_output <= end`）0 mismatch；接收任务几何 160×3 卡-轮匹配（BS1 core 33–40 各 1 行；BS32 core 28–55 共 256 行；BS512 core 28–55 共 4096 行）。

## 5. Combine 发端/收端配对、短探测、等待、提交与输出
`paired_last_observed_us` / `paired_output_done_us` 在发端行取自同轮对端（rank XOR 16）的 `last_observed_us` / `output_done_us`。480/480 卡-轮 `paired_rank == rank XOR 16` 且配对字段逐项一致；`last_return_us < paired_last_observed_us` 480/480。

| BS | 版本 | short_first_probe | 等待半区 short_half_ready | 等待成员 short_owner_ready | 首次返回 | 末次返回(last_return) | 收端 paired_last_observed | 收端 paired_output_done |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | R64 | 3.632 | 11.783 | 11.885 | 16.631 | 16.641 | 29.603 | 30.830 |
| 1 | R63fix | 3.1336 | 10.7478 | 10.8541 | 15.6895 | 15.6981 | 28.8638 | 30.2380 |
| 32 | R64 | 3.509 | 12.391 | 11.324 | 16.545 | 20.301 | 38.401 | 39.322 |
| 32 | R63fix | 2.9951 | 11.9516 | 10.7421 | 16.0209 | 19.9559 | 37.8799 | 38.6716 |
| 512 | R64 | n/a | n/a | n/a | 24.260 | 141.521 | 189.417 | 190.455 |
| 512 | R63fix | n/a | n/a | n/a | 24.9395 | 138.7388 | 189.2317 | 190.3222 |

- R64 相对 R63fix：BS1/BS32 short_first_probe +0.50/+0.51 µs、short_half_ready +1.04/+0.44 µs、short_owner_ready +1.03/+0.58 µs、last_return +0.94/+0.35 µs；BS512 first_return -0.68 µs、last_return +2.78 µs、paired_last_observed +0.19 µs、paired_output_done +0.13 µs。与 clean 结果表方向一致（BS1/BS32 combine 略慢）。
- **BS32 协议引用数（R64）**：发端 `last_return` 20.301（R63fix 19.9559），收端 `paired_last_observed` 38.401（37.8799），收端 `paired_output_done` 39.322（38.6716）µs。BS32 发端 `last_return`→收端 `paired_last_observed` 18.100 µs，观测→输出 0.921 µs；该间隔包含对端轮询/调度/接收路径，不能解释为纯网络时延。
- raw/packed 与成员返回（clean，160 卡-轮合计）：BS1 1280/0/160/0；BS32 40960/0/385/4730；BS512 0/655360/0/81790，与 R63fix 一致。scatter `relay/direct_member_post_us` 非零数 BS1 275/375、BS32 3815/3810、BS512 0/0；remote_reduce `short_polls` 非零行 BS1 160/160、BS512 0/5120、BS32 5115/5120。
- 不变量：480/480 `return_wqes == single_posts == owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`、`final_rows==BS`；每卡-轮 posts 行数合计 == owner_rows，每条 post `rows=1`；BS512 每 QP 每 rank-iter 最多 16 行；`member_rows` 合计 1280/40960/655360。

## 6. BS512 Combine 变长供给
- R64（160 卡-轮均值）：`rows25/50/75_post_us` = 66.6 / 90.3 / 112.8 µs；`rows` 均值 511.2 行/卡-轮；`first_post_us` 23.855、`last_post_us` 141.428 µs；`clipped_runs=0`；160/160 满足 quarter 里程碑单调。
- R63fix 对照：rows25/50/75 = 64.0938 / 89.3523 / 111.6045 µs，first/last_post = 24.5110 / 138.6484 µs；R64 首笔提前 0.66 µs、末笔推后 2.78 µs，与 last_return 推后 +2.78 µs 一致。

## 7. 结论、限制与归档索引
- 结论：R64 short-launch 三档正确性与证据链完整（133/133 检查通过）；clean 达标 2/6（BS512 dispatch 172.0692 < 203.713，BS512 combine 190.2666 < 200.000）。BS1/BS32 四项未达标，BS32 dispatch 仍差 +3.8094 µs。
- R64 机制确认：BS512 `suffix_prefetches=0` 且三段传输保留（Phase0/1/2 160/160 单调），BS1/BS32 所有 160 卡-轮均有后缀预读；folded Combine JIT 命中（与 R63fix 同入口）；dispatch fold/量化/路由计数与不变量全部通过。
- 性能结论：相对 R63fix，short-launch 在 BS1/BS32 没有收益（+0.17~+0.53 µs 轻微退化），BS512 dispatch -0.56 µs 小幅改善、combine +0.43 µs。
- 限制：未执行可选 128/129 Dispatch 分界扫描（`dispatch_boundary.csv` 未生成）；每帧 round tag/compare bitmap 为片上协议行为，未做逐 WQE/帧级事件计数；`suffix_prefetches` 仅统计发起次数非命中次数；clean 与 stages 分开报告；单次正式运行，未拼接被拒运行。
- 归档索引：`analysis_r64.txt`、`detail_r64.txt`、`r64_summary.csv`、`iterations.csv`、`dc_total.csv`、`admission.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv`、`dispatch_receive_timeline.csv`、`combine_pair_timeline.csv`、`case_0000{0,1,2}/normal/`、`evidence_ranks.tar.gz`、`folded_check.txt`、`folded_jit/`、`jitcheck_node0.txt`、`jitcheck_node1.txt`、`environment.json`、`checks_r64.txt`、`logs/`（两机构建、SHMEM、wheel、运行日志 .log.gz、脚本、退出码、锁持有日志）、`SHA256SUMS`。
