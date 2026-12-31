# RESULT EP32 R63 — EP32 接收标记归并与配对规约专用入口

> 更新 2026-12-31：修复提交 `8367fe6c` 的 folded 专用入口重跑结果已追加在文末「附：R63 修复重跑」，原始首测报告保留。

- 协议: `agent1/ep32-folded-entry-r63`（编号 R63，[PROTOCOL_EP32_FOLDED_ENTRY_R63.md](PROTOCOL_EP32_FOLDED_ENTRY_R63.md)）
- Agent: agent1
- 仓库: `Zhangyq-1999/DeepEP-Ascend`
- 被测提交: `ed65151aa2566ddb77bbc3de646fbbc0e9e37570`（协议分支 `agent1/ep32-folded-entry-r63`；父提交 R62 `880d8560c91b1b1f3b020fe9b0d223944f2fdc52`；PR #117 基线 `621167b`）
- 运行: ubx1 node0 16×Ascend 950 + ubx2 node1 16×Ascend 950 = EP32（32 ranks），容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行标识: `ep32-folded-entry-r63-20261231T0825Z`，run_id `12310029_glt0wahv`；节点启动 2026-12-31 08:27:47 (+08:00)，node0 完成 08:39:04、node1 完成 08:39:05，runner 退出码均为 0
- 归档: `tests/ubx/results/ep32-folded-entry-r63/ed65151aa2566ddb77bbc3de646fbbc0e9e37570/udma/ep32-folded-entry-r63-20261231T0825Z/`
- 配置: H4096/E640/K8/容量 512、normal seed 0、BF16 输入、Shared Smooth INT8 Dispatch、BF16 专家输出与 Combine；BS=[1,32,512]，warmup 5 / iterations 10 / 取后 5 轮，静态图回放、clean + stages，combine_input=dispatch（真实串联）
- 命令: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`；构建脚本 `r63_build_node.sh`（`build_shmem.py --rebuild` + 隔离 wheel），运行脚本 `r63_run_node.sh`；MASTER_PORT 56371，SHMEM endpoint 56372；未传 `--boundary`，因此未做可选 Dispatch 分界扫描，`dispatch_boundary.csv` 未生成（不阻塞三档回传）
- 环境: CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，每机独立隔离安装与 JIT 缓存 `ep32-r63-tmp/<tag>/node{0,1}`；源码 `ed65151aa...`，子模块 shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`，EP16 UDMA patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 构建产物: 两机各自独立构建的 wheel sha256 node0 `f2a3f41ec42618e97dbd5dc2634fc20783698ab81581815d50944fdbb72a9471`、node1 `79d4494811726741da3fc2d857bc277b52b6704b8fcaf528b4a7cb88205294ab`；两机重建 libshmem.so 与实际映射 `.libs/libshmem.so` 一致 `eec5868f894f8ecf36a19688f564fe4506e16dbe1a3b8f140486a434126e6970`；9 份启动/JIT 头文件哈希 32 卡一致并记录在 `environment.json`；SPOT cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`
- 设备锁: 两机宿主机分别对 `/data01/tiger/ep32.device.lock` 持排他 flock；node0 08:23:22 进入、node1 08:23:23 进入，08:27:31 双机同时拿到锁后 08:27:47 启动（启动间隔 0 s），08:39:11 双机释放；锁文件 inode 持锁前后未变化（node0 `66309:173015098`、node1 `66307:159913091`）。等待期间外部任务先持锁，未干扰或 kill
- 正确性: 3/3 点 PASS（dispatch / combine operator_status 均 `passed`，combine_input=`dispatch`，errors 为空，32 rank 全部通过）；等待 10/10 验证；时钟对齐 384/384、replay 384/384、stages 192/192、四来源 fold 960/960
- 自动检查: `checks_r63.txt` **114/114 OK, fails=0**
- 关键事实（folded 入口）: **未命中**，本轮不构成专用入口实测（详见第 3 节）

## 1. 验收结果（clean，µs；严格低于目标）
| BS | 算子 | clean | fastest | slowest | spread | target | margin | 判定 | vs R61 | vs R62 | stages |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 1 | dispatch | 32.1835 | 30.8844 | 33.3038 | 2.4194 | 31.462 | +0.7215 | FAIL | -0.0024 | +0.0736 | 34.6725 |
| 1 | combine | 34.1220 | 31.7942 | 36.7520 | 4.9578 | 30.324 | +3.7980 | FAIL | -0.0078 | +0.1725 | 41.0668 |
| 32 | dispatch | 39.4626 | 38.6638 | 40.7394 | 2.0756 | 36.417 | +3.0456 | FAIL | -0.2179 | -1.0389 | 42.6546 |
| 32 | combine | 43.4594 | 42.8986 | 44.2202 | 1.3216 | 39.341 | +4.1184 | FAIL | -0.7181 | -0.1505 | 50.5428 |
| 512 | dispatch | 172.2052 | 169.5018 | 175.7562 | 6.2544 | 203.713 | -31.5078 | PASS | -0.7886 | -0.4296 | 182.8285 |
| 512 | combine | 194.3892 | 188.2250 | 200.5746 | 12.3496 | 200.000 | -5.6108 | PASS | +0.2296 | +0.6091 | 205.1837 |

- 达标 2/6（BS512 dispatch / combine）。BS1、BS32 四项未达标，BS32 combine 余量最大 +4.1184 µs。
- 对比 R61/R62（clean，µs）：R61 D/C = BS1 32.1859/34.1298、BS32 39.6805/44.1775、BS512 172.9938/194.1596；R62 D/C = BS1 32.1099/33.9495、BS32 40.5015/43.6099、BS512 172.6348/193.7801。R63 相对 R62：dispatch BS1 +0.0736、BS32 -1.0389、BS512 -0.4296；combine BS1 +0.1725、BS32 -0.1505、BS512 +0.6091，均为小幅变化，未改变 BS1/BS32 未达标格局。
- BS512 dispatch 172.2052 µs，相对 R32 RDMA 基线 171.073 慢 +1.1322 µs（+0.66%）。
- 独立参考 PR #117 `621167b`（环境与构建形态不同，不能归因到单一修改）：D/C = BS1 32.3335/30.6775、BS32 41.5203/39.3598、BS512 170.0003/188.9611 µs。
- 表中 clean/stages 为全 32 卡后五轮均值；fastest/slowest/spread 为后五轮全 32 卡均值的最快/最慢卡差。逐轮均值见 `iterations.csv`，卡级分布见 `ranks.csv` / `summary.json`。clean 与 stages 分开报告，stages 不参与达标判定。

## 2. 真实 D+C 连跑（clean，µs；同档两项真实串联且精度均通过）
| BS | dispatch | combine | D+C | fastest | slowest | target | margin |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.1835 | 34.1220 | 66.3054 | 63.3120 | 68.7800 | 61.786 | +4.5194 |
| 32 | 39.4626 | 43.4594 | 82.9221 | 81.8800 | 84.1546 | 75.758 | +7.1641 |
| 512 | 172.2052 | 194.3892 | 366.5944 | 361.2424 | 374.1134 | 403.713 | -37.1186 |

- 来源 `dc_total.csv`，未用合计抵消单项退化；仅 BS512 D+C 低于目标。

## 3. Folded 专用入口命中检查（未命中，回传环境与 JIT 源）
协议要求在固定 Smooth INT8 Dispatch 配置下检查两种 Combine JIT 源均带 `DEEPEP_EP32_FOLDED`，并报实际设备 UB 字节数与静态指令体积。本轮 `csrc/runtime/jit.hpp` 的 guard 条件未满足：模板参数中 CombinePut 的 UB 参数实际为 `221184`（216 KiB），而 guard 要求 `jit_num_ubuf_bytes_per_vec_core() == 262144U`（256 KiB），因此 `#define DEEPEP_EP32_FOLDED 1` 未被插入。

- 两机 JIT 缓存各 2 个 `combine_put.*` 变体，4/4 份 `kernel.asc` 中 `DEEPEP_EP32_FOLDED` occurrences=0；模板实例化均为 `CombinePut<8, 4096, 8, 640, 221184, false, true, false/true>`。
- 实际设备 UB 字节数 = **221184**（与 combine_ub_bytes 输出一致，≠ guard 262144）。
- 静态指令体积（两机一致）：
  - profile=false：`kernel.o` 698024 B，`.text` 670064 B，kernel.o sha256 `fc4a9eebbcbe3b8ba0054faa54396b5ca19bb629404ed264b393eff50963d28e`，kernel.asc sha256 `fb29c53a90eec72cffaad3d6a4862a672763a770dd4f08c2ff87bf7c19682a86`
  - profile=true：`kernel.o` 803512 B，`.text` 775536 B，kernel.o sha256 `29728ff098b1c300f7d8aa7155607a02f8115d05964b63602747a090535a1991`，kernel.asc sha256 `fb176abc5d5e778bcd5c4fdbe7690056169e446ec8c487fb08e6d2ef79bd2cd1`
- 归档已按协议回传环境与 JIT 源：`folded_jit/node0/`、`folded_jit/node1/`（每机 2 个变体的 `kernel.asc` 与 `meta.json`）、`folded_check.txt`、`environment.json`。
- 依据 R63 协议“若未命中，回传环境和 JIT 源，不算专用入口实测”，本轮性能数据仅为**非 folded 通用路径**结果，不对 folded 专用入口收益作任何结论；离线代码体积差异也不能直接证明动态取指收益。

## 4. Dispatch 接收核时间线与 tail 对比
每 BS 160 个 (rank, iteration) 卡-轮（iterations 5..9）；对接收核取该卡-轮最晚值后统计。完整 480 行见 `dispatch_receive_timeline.csv`，逐核 32×5×56 行见 `dispatch_cores.csv.gz`，逐卡-轮字段见 `dispatch_tail.csv`。

| 指标 (µs)，mean (max) | BS1 R63 | BS1 R62 | BS32 R63 | BS32 R62 | BS512 R63 | BS512 R62 |
|---|---:|---:|---:|---:|---:|---:|
| Count 结束 | 24.054 (27.105) | 24.182 (27.181) | 24.653 (27.136) | 24.497 (26.167) | 34.575 (40.571) | 34.231 (40.692) |
| 任务就绪 tasks_ready | 27.695 (31.664) | 27.660 (30.972) | 29.425 (32.808) | 28.718 (31.174) | 39.687 (47.293) | 38.774 (45.043) |
| 首批到达（BS1/32 recv 核；BS512 paired） | 28.204 (32.420) | 28.142 (31.561) | 33.361 (35.749) | 33.255 (35.831) | 33.310 (39.147) | 32.691 (38.070) |
| 末次到达（同上口径） | 28.906 (32.739) | 28.892 (31.778) | 38.209 (41.674) | 38.054 (41.016) | 137.422 (150.361) | 137.317 (149.478) |
| 末次写出 rx_last_output | 31.022 (35.613) | 30.744 (33.841) | 38.894 (42.355) | 38.742 (41.679) | 165.033 (171.757) | 166.785 (173.510) |
| 扇出核结束 fanout_end | 24.617 (28.573) | 24.740 (27.380) | 31.247 (33.495) | 31.306 (33.491) | n/a | n/a |
| 该卡 end | 31.753 (36.336) | 31.637 (34.921) | 39.723 (42.875) | 39.509 (42.341) | 179.867 (189.593) | 178.153 (184.648) |

注：BS1/BS32 取接收核 `recv_first_arrive_us`/`recv_last_arrive_us`，BS512 取 `paired_first_arrive_us`/`paired_last_arrive_us`（BS512 接收核 first/last 为 149.782 (154.367) / 163.571 (169.328)，R62 对应 150.575 (154.187) / 165.115 (171.280)）；BS512 无 fanout 结束列。全部字段逐卡-轮值见 `dispatch_tail.csv`，口径重算见 `analysis_r63.txt`。

- 逐卡轮询/消费核时间（对每卡 `receive_tasks>0` 接收核求和，**非墙钟可加值**，仅作相对比较；mean/max）：
  - BS1：poll accum 5.873/12.463（R62 6.915/13.654）；consume accum 19.462/25.889（R62 17.048/19.147）
  - BS32：poll accum 59.065/85.780（R62 72.199/101.744）；consume accum 141.552/158.587（R62 141.468/154.687）
  - BS512：poll accum 1787.280/1875.408（R62 1768.043/1855.245）；consume accum 1524.978/1557.245（R62 1603.834/1627.238）
  - poll+consume 累计/窗口比：BS1 79.824%（R62 75.849%）、BS32 505.355%（R62 541.023%）、BS512 1841.898%（R62 1892.925%）；该比值含多核求和，不能当延迟比例。
- 最晚收尾核 `last_core` 角色分布（160 卡-轮）：BS1 receive 159 / expand 1（R62 157/3）；BS32 receive 115 / expand 45（R62 129/31，R62 文档所述 129/160 即接收核收尾）；BS512 stripe 118 / expand 42（R62 107/53）。R63 的 `last_core` 核集合与 R62 不完全相同：BS1 主要为 core 33–40（core 16 出现 1 次）；BS32 核 8、10–15 共 45 次 + 核 28–55 共 115 次；BS512 核 0–7、9、11、13、14、16–23。逐核计数见 `detail_r63.txt`。
- 接收任务几何：每 BS 160/160 卡-轮满足接收任务总数 = 8×BS；BS1 core 33–40 每核 1 行（8）；BS32 core 28–55 共 28 核（33–36 各 10 行、其余 24 核各 9 行，合计 256）；BS512 core 28–55 共 28 核（28–35 各 147 行、36–55 各 146 行，合计 4096）。
- 最差卡次：dispatch end 最大 BS1 36.336（r15,i5）、BS32 42.875（r25,i8）、BS512 189.593（r16,i7）；`rx_last_output` 最大分别 35.613（r15,i5）、42.355（r25,i8）、171.757（r7,i7）。后五轮分布与全部卡次在 `dispatch_tail.csv`。
- Dispatch 不变量（114 项检查覆盖）：raw/packed 行数与 R62 完全一致（BS1 raw_members=1280、packed=0、raw_returns=160、packed_returns=0；BS32 40960/0/385/4730；BS512 0/655360/0/81790），`reuse_ticks_us` 全 0；`explicit_roce_quiets=0`；BS1 `active_qps=1,directory_qps=1,paired_wqes=2,paired_wire_bytes=5120,local_route_bytes=704,quantized_rows=1`；BS32 `active=8,dir=1,paired_wqes=9,bytes=148992,local_route_bytes=8192,quantized=32`；BS512 `active=8,dir=0,paired_wqes=48,bytes=2386176,local_route_bytes=0,quantized=512,stripe_ticket_bytes=256`；BS512 三段传输（phase0/1/2）160/160 存在；tail 链 `receive_count_end <= tasks_built <= rx_last_output <= end` 与接收核链 `recv_count_end <= prefix_join_end <= prefix_ready <= prefix_loaded <= tasks_built <= rx_last_output <= end` 均 0 mismatch。

## 5. Combine 发端/收端配对、短探测、等待、提交与输出
`paired_last_observed_us` / `paired_output_done_us` 在发端行取自同轮对端（rank XOR 16）的 `last_observed_us` / `output_done_us`，不把 `last_return_us` 当末收，也不把两者之差当纯网络时延。480/480 卡-轮 `paired_rank == rank XOR 16` 且配对字段逐项一致；`last_return_us < paired_last_observed_us` 480/480。

| BS | 版本 | short_first_probe | 等待半区 short_half_ready | 等待成员 short_owner_ready | 首提交(本地) | 末提交(远端) | 首次返回 | 末次返回(last_return) | 收端观测 paired_last_observed | 收端输出 paired_output_done |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | R63 | 5.9941 | 13.8839 | 14.0145 | 6.4228 | 6.5001 | 18.5235 | 18.5321 | 31.7564 | 33.3252 |
| 1 | R62 | 5.9628 | 13.8361 | 13.9419 | 6.4501 | 6.5193 | 18.4760 | 18.4846 | 31.6492 | 33.2150 |
| 32 | R63 | 5.9517 | 15.3547 | 14.3114 | 7.5727 | 8.5308 | 19.4449 | 23.4723 | 41.3965 | 42.3563 |
| 32 | R62 | 6.0622 | 15.3334 | 14.2792 | 7.4482 | 8.4231 | 19.5194 | 23.3117 | 41.3266 | 42.2885 |
| 512 | R63 | n/a（无短探测） | n/a | n/a | 64.1907 | 79.1455 | 30.0010 | 142.7757 | 193.6140 | 194.6662 |
| 512 | R62 | n/a（无短探测） | n/a | n/a | 64.1433 | 78.7919 | 30.0905 | 142.7395 | 193.5095 | 194.5477 |

- **BS32 与 R62 三个协议引用数对比**：发端本地 `last_return` **23.4723**（R62 23.3117 / 协议引用 23.312），收端 `paired_last_observed` **41.3965**（R62 41.3266 / 协议引用 41.327），收端 `paired_output_done` **42.3563**（R62 42.2885 / 协议引用 42.289）µs；三者均较 R62 高 0.05–0.16 µs。
- BS32 发端 `last_return`→收端 `paired_last_observed` 为 17.9242 µs（R62 18.0149），观测→输出 0.9598 µs（R62 0.9619）；该间隔包含对端轮询/调度/接收路径，不能解释为纯网络时延。
- 短列表探测：BS1 `short_polls` 5.3187 / `short_inputs` 11.2812（R62 5.4000/11.6000）；BS32 258.8875 / 535.8062（R62 249.3250/508.5688）；BS512 所有 remote_reduce 核 `short_polls=0, short_inputs=0`（与 R62 一致）。w0 half/relay/owner misses 三档均为 0。
- raw/packed 与成员返回（clean，160 卡-轮合计）：

| BS | raw_members | packed_members | raw_returns | packed_returns | member_rows | reuse_ticks_us |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1280 | 0 | 160 | 0 | 1280 | 0 |
| 32 | 40960 | 0 | 385 | 4730 | 40960 | 0 |
| 512 | 0 | 655360 | 0 | 81790 | 655360 | 0 |

  与 R62 逐项一致。scatter 核 `relay_member_post_us`/`direct_member_post_us` 非零数：BS1 275/375、BS32 3815/3810、BS512 0/0（R62 一致）；remote_reduce 核 `short_polls` 非零行：BS1 160/160、BS32 5115/5120、BS512 0/5120（R62 一致）。
- 行数/字节与不变量：480/480 卡-轮 `return_wqes == single_posts == owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`、`final_rows==BS`；每卡-轮 `posts rows sum == owner_rows`，每条 post `rows=1`。BS1/BS32/BS512 的 `roce_posts` 条数分别 160/5115/81790，payload 合计 1,392,640 / 32,412,160 / 502,517,760 B，每 QP 每 rank-iter 最多 16 行（BS512 达 16）；成员行合计 1280/40960/655360，半区小计 `half_payload_bytes` 均值 17136/519792/5852736 B，跨机回传 `return_bytes` 均值 8704/202576/3140736 B（含填充与轮次，逐卡值见 `combine_tail.csv`）；BS512 `posts_after_prefetch` 非零（均值 390.21），与 R62 一致不强制为 0。
- 最差卡-轮：combine `end_us` 最大 BS1 36.587（r3,i6）、BS32 44.926（r12,i6）、BS512 213.595（r16,i8）；`paired_last_observed_us` 最大 34.940（r19,i6）/ 43.662（r28,i6）/ 208.853（r0,i8）；`paired_output_done_us` 最大 36.431 / 44.588 / 210.133；`last_return_us` 最大 21.224（r18,i6）/ 26.746（r0,i8）/ 151.317（r10,i8）。后五轮逐次与线性分布见 `combine_pair_timeline.csv`（480 行）及 `iterations.csv`。

## 6. BS512 Combine 变长供给与压缩路径（R63 vs R62）
- R63（160 卡-轮均值）：`rows25/50/75_post_us` = 67.2986 / 93.2903 / 115.8902 µs；`payload25/50/75_post_us` 同值 67.2986 / 93.2903 / 115.8902 µs；末笔 `last_post_us` 142.6803 µs（最大 151.257）；`first_post_us` 29.5781；`prep_core_us` 1340.5432、`issue_core_us` 576.3604、`codec_stall_core_us` 392.9940；按 `rows` 总量 511.1875 行/卡-轮折算，准备成本约 2.6224 µs/行、构造下发成本约 1.1275 µs/行；`model_idle_us` 13.0474、`model_max_idle_us` 3.4474；`clipped_runs=0`。
- R62 对照：`rows25/50/75/last` = 67.4671 / 93.2872 / 115.7522 / 142.6456 µs；`payload25/50/75` 同值；`prep_core_us` 1339.0950、`issue_core_us` 575.2869；`model_idle_us` 13.2749、`model_max_idle_us` 3.2949；`clipped_runs=0`。R63 供给曲线与 R62 基本一致（首末与四分位差均在 ±0.15 µs 内）。
- BS512 160/160 满足 rows/payload 25%≤50%≤75%≤last 单调，`roce_supply.csv` 首末笔与 `roce_posts.csv` 一致；`clipped` posts 0、供给 clipped_runs 0；packed_returns 81790、raw_members 0，压缩路径与 R61/R62 相同。供给模型按单卡 25 GB/s 推算，不含报文开销、邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。

## 7. 结论、限制与归档索引
- 结论：R63 三档正确性与证据链完整（114/114 检查通过）；clean 达标 2/6（BS512 dispatch 172.2052 < 203.713，BS512 combine 194.3892 < 200.000）；BS1/BS32 四项未达标。相对 R62 变化均为亚微秒至约 1 µs 量级（BS32 dispatch -1.0389 µs、BS512 dispatch -0.4296 µs，其余变化见第 1 节）。
- **Fold 专用入口未命中**（UB 221184 ≠ guard 262144），本轮不能用于评价 folded 入口；dispatch 回退到通用路径后 BS32 dispatch 略快于 R62、BS1 略慢，不能归因于 folded 入口。
- 限制：未执行可选 128/129 Dispatch 分界扫描（无分配窗口，`dispatch_boundary.csv` 未生成）；每帧 round tag/compare bitmap 为片上协议行为，未在逐 WQE/帧级留事件计数，只能由 raw/packed 返回计数、成员/配对检查与正确性间接验证；clean 与 stages 分开报告，stages 均高于 clean；单次正式运行，未拼接被拒运行。
- 归档索引：`analysis_r63.txt`（验收/对比/供给/结论）、`detail_r63.txt`（逐卡 tail、轮询消费、配对、folded 摘要）、`r63_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv`、`dispatch_receive_timeline.csv`、`combine_pair_timeline.csv`、`case_0000{0,1,2}/normal/`（result/dispatch_result/combine_result/32 份 progress_rank jsonl）、`evidence_ranks.tar.gz`（全部 loaded_rank、时钟/缓存、replay、stages 原始证据）、`folded_check.txt`、`folded_jit/`、`environment.json`、`checks_r63.txt`、`logs/`（两机构建、SHMEM、wheel、运行日志 .log.gz、脚本、退出码、锁持有日志）、`SHA256SUMS`。

---

# 附：R63 修复重跑（commit `8367fe6c`，folded 入口命中）

> 本文保留首测（`ed65151aa`，folded 入口未命中）记录不删改；下方为协议分支后续修复提交 `8367fe6c` 的重跑结果，用于完成 folded 专用入口的正式实测。

- 被测提交: `8367fe6c06f743a849f600f852ef5256b98c3dca`（协议分支 `agent1/ep32-folded-entry-r63`，修复首测 `ed65151aa2566ddb77bbc3de646fbbc0e9e37570`；父提交 R62 `880d8560c91b1b1f3b020fe9b0d223944f2fdc52`；PR #117 基线 `621167b`）
- 运行标识: `ep32-folded-entry-r63fix-20261231T0130Z`，run_id `12310128_lawuniy3`；节点启动 2026-12-31 09:27:29 (+08:00)，node0 完成 09:36:43、node1 完成 09:36:44，runner 退出码均为 0
- 归档: `tests/ubx/results/ep32-folded-entry-r63/8367fe6c06f743a849f600f852ef5256b98c3dca/udma/ep32-folded-entry-r63fix-20261231T0130Z/`
- 命令: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`；构建脚本 `r63fix_build_node.sh`（`build_shmem.py --rebuild` + 隔离 wheel），运行脚本 `r63fix_run_node.sh`；MASTER_PORT 57371，SHMEM endpoint 57372；未传 `--boundary`（`dispatch_boundary.csv` 未生成，不阻塞回传）
- 环境: CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，隔离安装与 JIT 缓存 `ep32-r63fix-tmp/<tag>/node{0,1}`；源码 `8367fe6c...`，shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- 构建产物: wheel sha256 node0 `318423e7a8a5aa29fc74483e902a6db0ffdf936ca75e50cbe8bd03ba013b5dc8`、node1 `478f87efa28fc1542b3f40dee437484b90369309a7ccb797bda1a2e39f8f78ec`；两机重建 libshmem.so 与实际映射 `.libs/libshmem.so` 一致 `eec5868f894f8ecf36a19688f564fe4506e16dbe1a3b8f140486a434126e6970`；9 份启动/JIT 头文件哈希 32 卡一致；SPOT cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`
- 设备锁: 两机宿主机排他 flock `/data01/tiger/ep32.device.lock`；node0 09:27:12 进入、node1 09:27:13 进入，09:27:13 双机同时持锁后 09:27:29 启动（同时启动），09:36:55 双机释放；锁文件 inode 前后未变化（node0 `66309:173015098`、node1 `66307:159913091`）
- 正确性: 3/3 点 PASS（dispatch / combine `operator_status` 均 `passed`，`combine_input=dispatch`，errors 为空，32 rank 全部通过）；等待 10/10；时钟对齐 384/384、replay 384/384、stages 192/192、四来源 fold 960/960
- 自动检查: `checks_r63fix.txt` **115/115 OK, fails=0**（增加 1 项 folded 命中检查）
- 关键事实（folded 入口）: **命中** —— 两机 clean（profile=false）与 stages（profile=true）共 4/4 份 Combine JIT 源均带 `#define DEEPEP_EP32_FOLDED 1`，协议核对脚本两机 rc=0

## F1. Folded 专用入口命中检查（命中）

修复提交 `8367fe6c` 将 folded Combine 的 guard 从硬编码 `262144` 改为 launcher 的 UB 预算 `221184`（216 KiB），实际模板实例化为 `CombinePut<8, 4096, 8, 640, 221184, false, true, true|false>`。

- 实测设备 UB 字节数 = **221184**（与首测一致；首测 guard 262144 导致未命中）。
- 两机 JIT 缓存各 2 个 `combine_put.*` 变体，4/4 份 `kernel.asc` 中 `#define DEEPEP_EP32_FOLDED 1` 存在；两机 `kernel.asc` / `kernel.o` 哈希完全一致。
- 静态指令体积（两机一致，相对首测非 folded 通用路径显著缩小，说明静态专用化生效）：
  - profile=true（stages）：`kernel.o` 68160 B，`.text` 59504 B；kernel.o sha256 `cc55342e14fdc1dab83ad649dedbcc8cf02e556d0b900ac6c3d9777484af2713`，kernel.asc sha256 `4c90773b3947bb8114cdd9c23903f925a4fd26706bb6eca082c4a2c715a4402c`
  - profile=false（clean）：`kernel.o` 54848 B，`.text` 46192 B；kernel.o sha256 `914afee8a1f77e5eb4fc17bc019bf56235d8353452a72d5ae62b400c97292eb0`，kernel.asc sha256 `fbc9b9ef438504fec87f42e05bfec934cfacdfc8c70d175309a877f056111246`
  - 首测非 folded 对照（ed65151）：profile=false `kernel.o` 698024 B / `.text` 670064 B；profile=true 803512 B / 775536 B
- 归档: `folded_jit/node0/`、`folded_jit/node1/`、`folded_check.txt`、`jitcheck_node0.txt`、`jitcheck_node1.txt`、`environment.json`。

## F2. 验收结果（clean，µs；严格低于目标）

| BS | 算子 | clean | fastest | slowest | spread | target | margin | 判定 | vs R63首测 | 变化 | stages |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 1 | dispatch | 31.9056 | 30.7720 | 33.2204 | 2.4484 | 31.462 | +0.4436 | FAIL | -0.2779 | -0.86% | 34.5348 |
| 1 | combine | 30.7329 | 28.5660 | 32.2858 | 3.7198 | 30.324 | +0.4089 | FAIL | -3.3890 | -9.93% | 37.5959 |
| 32 | dispatch | 39.6973 | 38.5664 | 40.8726 | 2.3062 | 36.417 | +3.2803 | FAIL | +0.2347 | +0.59% | 42.0856 |
| 32 | combine | 39.6834 | 38.4908 | 40.4442 | 1.9534 | 39.341 | +0.3424 | FAIL | -3.7760 | -8.69% | 46.5149 |
| 512 | dispatch | 172.6282 | 170.4434 | 175.5376 | 5.0942 | 203.713 | -31.0848 | PASS | +0.4230 | +0.25% | 182.3014 |
| 512 | combine | 189.8366 | 185.7564 | 195.2848 | 9.5284 | 200.000 | -10.1634 | PASS | -4.5526 | -2.34% | 200.3415 |

- 达标 2/6（BS512 dispatch / combine）。BS1 combine 差 +0.4089 µs、BS32 combine 差 +0.3424 µs，已接近目标；dispatch BS1/BS32 仍差 +0.4436 / +3.2803 µs。
- Folded 入口归因：dispatch 路径未改，clean 变化 BS1/32/512 = -0.2779/+0.2347/+0.4230 µs（同档跑次波动）；combine 命中 folded 后 clean 变化 -3.3890/-3.7760/-4.5526 µs（-9.93%/-8.69%/-2.34%），stages 变化 -3.4709/-4.0279/-4.8422 µs。Combine 收益与首测未命中形成直接对照。
- 相对 R62（clean，µs，R62 D/C = 32.1099/33.9495、40.5015/43.6099、172.6348/193.7801）：dispatch -0.2043/+0.2347/-0.0067，combine BS1 -3.2166、BS32 -3.9265、BS512 -3.9435。
- BS512 dispatch 172.6282 µs，相对 R32 RDMA 基线 171.073 慢 +1.5552 µs（+0.91%）。
- 表中 clean/stages 为全 32 卡后五轮均值；fastest/slowest/spread 为后五轮全 32 卡均值的最快/最慢卡差；clean 与 stages 分开报告，stages 不参与达标判定。

## F3. 真实 D+C 连跑（clean，µs；同档两项真实串联且精度均通过）

| BS | dispatch | combine | D+C | fastest | slowest | target | margin | vs R63首测 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 31.9056 | 30.7329 | 62.6385 | 59.5744 | 65.0230 | 61.786 | +0.8525 | 66.3054 (-3.6669) |
| 32 | 39.6973 | 39.6834 | 79.3807 | 77.0572 | 81.1392 | 75.758 | +3.6227 | 82.9221 (-3.5413) |
| 512 | 172.6282 | 189.8366 | 362.4648 | 357.0186 | 370.8224 | 403.713 | -41.2482 | 366.5944 (-4.1295) |

- 来源 `dc_total.csv`，未用合计抵消单项退化；BS512 D+C 达标；BS1 仅差 +0.8525 µs。

## F4. Dispatch 接收核时间线与 tail（fix vs 首测）

| 指标 (µs)，mean (max) | BS1 fix | BS1 首测 | BS32 fix | BS32 首测 | BS512 fix | BS512 首测 |
|---|---:|---:|---:|---:|---:|---:|
| Count 结束 | 23.989 (27.285) | 24.054 (27.105) | 24.622 (26.511) | 24.653 (27.136) | 34.704 (40.281) | 34.575 (40.571) |
| 任务就绪 tasks_ready | 27.539 (30.627) | 27.695 (31.664) | 29.505 (32.184) | 29.425 (32.808) | 39.731 (45.185) | 39.687 (47.293) |
| 首/末到达（BS1/32 recv核；BS512 paired） | 28.053 / 28.689 (max 31.581) | 28.204 / 28.906 (max 32.739) | 33.036 / 37.710 (max 39.763) | 33.361 / 38.209 (max 41.674) | 33.216 / 137.244 (max 145.244) | 33.310 / 137.422 (max 150.361) |
| 末次写出 rx_last_output | 30.879 (33.840) | 31.022 (35.613) | 38.413 (40.768) | 38.894 (42.355) | 164.704 (174.586) | 165.033 (171.757) |
| 扇出核结束 fanout_end | 24.521 (27.731) | 24.617 (28.573) | 31.116 (32.588) | 31.247 (33.495) | n/a | n/a |
| 该卡 end | 31.624 (34.415) | 31.753 (36.336) | 39.147 (42.303) | 39.723 (42.875) | 179.359 (185.741) | 179.867 (189.593) |

- BS512 接收核 first/last：fix 149.523 (max 153.048) / 163.362 (max 173.914)，首测 149.782 (154.367) / 163.571 (169.328)。
- 逐卡轮询/消费累计（mean/max，多核求和不可当墙钟）：BS1 poll 5.768/13.372、consume 19.780/27.980；BS32 poll 56.757/81.646、consume 140.365/159.140；BS512 poll 1776.845/1879.279、consume 1523.321/1544.044；poll+consume/窗口比 BS1 80.872%、BS32 503.786%、BS512 1840.306%。
- Dispatch 路径未改动：raw/packed 与首测、R62 逐项一致（BS1 1280/0/160/0；BS32 40960/0/385/4730；BS512 0/655360/0/81790），`reuse_ticks_us` 全 0；tail 链与接收核链 0 mismatch；最差卡次 dispatch end 最大 BS1 34.415、BS32 42.303、BS512 185.741 µs。

## F5. Combine 发端/收端配对、短探测、等待、提交与输出（fix vs 首测）

| BS | 版本 | short_first_probe | 等待半区 short_half_ready | 等待成员 short_owner_ready | 首次返回 | 末次返回(last_return) | 收端 paired_last_observed | 收端 paired_output_done |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | R63fix | 3.1336 | 10.7478 | 10.8541 | 15.6895 | 15.6981 | 28.8638 | 30.2380 |
| 1 | R63首测 | 5.9941 | 13.8839 | 14.0145 | 18.5235 | 18.5321 | 31.7564 | 33.3252 |
| 32 | R63fix | 2.9951 | 11.9516 | 10.7421 | 16.0209 | 19.9559 | 37.8799 | 38.6716 |
| 32 | R63首测 | 5.9517 | 15.3547 | 14.3114 | 19.4449 | 23.4723 | 41.3965 | 42.3563 |
| 512 | R63fix | n/a（无短探测） | n/a | n/a | 24.9395 | 138.7388 | 189.2317 | 190.3222 |
| 512 | R63首测 | n/a（无短探测） | n/a | n/a | 30.0010 | 142.7757 | 193.6140 | 194.6662 |

- **BS32 协议引用数（fix）**：发端 `last_return` 19.9559（首测 23.4723 / 协议引用 23.312），收端 `paired_last_observed` 37.8799（首测 41.3965 / 协议引用 41.327），收端 `paired_output_done` 38.6716（首测 42.3563 / 协议引用 42.289）µs；folded 入口使三项一致前移约 3.5–3.7 µs。
- BS32 发端 `last_return`→收端 `paired_last_observed` 17.9239 µs（首测 18.0149），观测→输出 0.7917 µs（首测 0.9600）；该间隔包含对端轮询/调度/接收路径，不能解释为纯网络时延。
- 短探测等待与成员就绪同向下降（BS1/BS32 `short_first_probe` -2.86/-2.96 µs，owner/half ready -3.1~-3.6 µs），BS512 首/末返回与观测/输出同样整体前移 4–5 µs。
- raw/packed 与成员返回（clean，160 卡-轮合计）：BS1 1280/0/160/0；BS32 40960/0/385/4730；BS512 0/655360/0/81790；scatter `relay/direct_member_post_us` 非零数 BS1 275/375、BS32 3815/3810、BS512 0/0；remote_reduce `short_polls` 非零行 BS1 160/160、BS32 5115/5120、BS512 0/5120 —— 均与首测、R62 一致。
- 配对与不变量：480/480 卡-轮 `paired_rank == rank XOR 16`、配对字段一致、`last_return_us < paired_last_observed_us`；`return_wqes == single_posts == owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`、`final_rows==BS` 均成立。
- 最差卡-轮：combine `end_us` / `paired_last_observed_us` / `paired_output_done_us` 最大值 BS1 31.673（观测）/33.261（输出），BS32 39.846/40.683，BS512 199.876/201.506；`last_return_us` 最大 BS1 18.705、BS32 23.896、BS512 146.403 µs。逐卡-轮分布见 `combine_pair_timeline.csv` 与 `iterations.csv`。

## F6. BS512 Combine 变长供给（R63fix vs 首测）

- 160 卡-轮均值：`rows25/50/75_post_us` = 64.0938 / 89.3523 / 111.6045 µs；`first_post_us` 24.5110、`last_post_us` 138.6484 µs（最大 146.341）；`rows` 均值 511.1875 行/卡-轮；`clipped_runs=0`。
- 首测对照：`rows25/50/75` = 67.2986 / 93.2903 / 115.8902 µs；`first_post_us` 29.5781、`last_post_us` 142.6803（最大 151.257）；`clipped_runs=0`。四分之一分位与首末笔均提前约 3.2–5.1 µs，与收端返回整体前移一致。
- 160/160 满足 rows/payload 25%≤50%≤75%≤last 单调，`roce_supply.csv` 首末笔与 `roce_posts.csv` 一致；packed_returns 81790、raw_members 0，压缩路径与 R61/R62/首测相同；供给模型按单卡 25 GB/s 推算，不能单独证明 NIC 断流。

## F7. 结论、限制与归档索引（修复重跑）

- 结论：修复提交 `8367fe6c` 重跑完成，三档正确性与证据链完整（115/115 检查通过），**folded 专用入口在两机 clean+stages 均命中**；clean 达标 2/6（BS512 dispatch 172.6282 < 203.713，BS512 combine 189.8366 < 200.000），BS1 combine（+0.4089）与 BS32 combine（+0.3424）接近目标但未达标，BS1/BS32 dispatch 仍未达标。
- Folded 入口收益：相对同一协议首测，dispatch（对照，未改路径）+0.42/-0.28/+0.23 µs 波动内持平，combine 在 BS1/BS32/BS512 分别 -3.3890/-3.7760/-4.5526 µs（-9.93%/-8.69%/-2.34%），证据链（模板实例化、宏注入、静态体积缩小、设备 UB 221184）齐全。
- 限制：未执行可选 128/129 Dispatch 分界扫描（`dispatch_boundary.csv` 未生成）；每帧 round tag/compare bitmap 为片上协议行为，未做逐 WQE/帧级事件计数；clean 与 stages 分开报告；单次正式运行，未拼接被拒运行。
- 归档索引：`analysis_r63fix.txt`、`detail_r63fix.txt`、`r63_summary.csv`、`iterations.csv`、`dc_total.csv`、`admission.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv`、`dispatch_receive_timeline.csv`、`combine_pair_timeline.csv`、`case_0000{0,1,2}/normal/`、`evidence_ranks.tar.gz`、`folded_check.txt`、`folded_jit/`、`jitcheck_node0.txt`、`jitcheck_node1.txt`、`environment.json`、`checks_r63fix.txt`、`logs/`、`SHA256SUMS`（184 项）。
