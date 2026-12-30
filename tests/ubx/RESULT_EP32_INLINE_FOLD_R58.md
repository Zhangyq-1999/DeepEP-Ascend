# EP32 Inline Fold R58 结果

- 协议：`agent1/ep32-inline-fold-r58` @ `7f145ea3319319f772f9a3f8b3e08585a1276498`（父版本 R57 `60dc31e6ac2d54d132e0c52b9975327906fa825f`）
- 协议文档：`tests/ubx/PROTOCOL_EP32_INLINE_FOLD_R58.md`
- 结果分支：`agent1/ep32-inline-fold-r58-results`
- 归档路径：`tests/ubx/results/ep32-inline-fold-r58/7f145ea3319319f772f9a3f8b3e08585a1276498/udma/ep32-inline-fold-r58-20261231T0100Z/`
- benchmark run：`12301659_qnahmarp`，run tag：`ep32-inline-fold-r58-20261231T0100Z`
- 日期：2026-12-31（01:08 完成）
- 设备：ubx1（node-0，16×Ascend 950）+ ubx2（node-1，16×Ascend 950），EP32，56 核 Cube、E640（每卡 20 个专家）
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`（SHA256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`）
- 构建：独立目录 `/data00/zyq/ep32-r58-src`，shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`，patch SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，`libshmem.so` 构建与 32 卡实际加载 SHA256 均为 `682a63d05aef3494209d8b393577ae224f1227f951593b43d9f6e6528b040429`；wheel node0 `a543dd471204757a47441f10b622a988508623aab41483c1af8b6ea26c7be97c`（16 卡）、node1 `d0c16fe9cd92c7e8a8eaebb4d634e428db12007836cc68d24a5e184273b705b9`（16 卡）；32 卡全部从本轮独立 `ep32-r58-tmp/<tag>/node{0,1}/ep32-dc.*/pkg` 导入，9 份 JIT/启动头文件哈希 32 卡一致
- virtualTopology：`/data00/zyq/topo/virtualTopology.xml`，SHA256 `07cd5d92925f6fab2c1132fb1aa41a9c2367542f74973589526605a86d685212`（两机一致）
- 端口：`MASTER_PORT=51371`，`DEEPEP_SHMEM_ENDPOINT=tcp://<MASTER_ADDR>:51372`
- 运行参数（按协议）：`H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512`，`route=normal`，`combine_input=dispatch`，`modes=clean,stages`，`perf_tail=5 warmup=5 num_iters=10`（取后 5 轮 selected_iterations=5..9 全 32 卡均值；每轮 cold + 激活回填 + L2/ICache 刷新 + 时钟对齐）
- 命令（两节点分别执行）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 设备锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098`，node1 inode `66307:159913091`）；00:58:31 两机同时持锁，00:58:48 两机同时启动（间隔 0 s；启动前已确认两机 16/16 NPU 空闲且无测试进程），持锁覆盖全程至两机退出；node0/node1 NODE_DONE 01:08:41/01:08:42、runner exit=0，01:08:50 释放；inode 未变化、锁文件未改写，未 kill/干扰外部任务（持锁前等待外部 ep32-grid 任务释放，另有外部 PR117 排队任务，均未干扰）

## 结论

3 个 BS 共 6 个性能目标命中 **2/6**：**BS512 Dispatch 达标（172.6491 < 203.713，余量 −31.0639 µs）**、**BS512 Combine 达标（193.2800 < 200.000，余量 −6.7200 µs）**；BS1 与 BS32 的 Dispatch、Combine 均未达严格目标。正确性 3/3 passed，`combine_input=dispatch` 三档均由真实 Dispatch 生成 handle；`checks_r58.txt` 104/104 OK。整体因性能未全达为 partial（2/6），不是执行失败，测试、解析与证据均完整。

R58 相对直接对照 R57 与 R56（clean，µs）：
- BS1 Dispatch **32.2717（vs R57 −0.6399，vs R56 +0.1581）**、Combine **33.3303（vs R57 −1.0660，vs R56 −0.6222）**；stages：Dispatch 34.4758、Combine 41.6129。
- BS32 Dispatch **39.7449（vs R57 −1.9734，vs R56 −2.2324）**、Combine **43.1297（vs R57 −1.3078，vs R56 −0.8004）**；stages：Dispatch 42.1662、Combine 50.5441。
- BS512 Dispatch **172.6491（vs R57 −0.0897，vs R56 +0.0383）**、Combine **193.2800（vs R57 −5.2362，vs R56 −0.6391）**；stages：Dispatch 181.9988、Combine 205.6608。

机制定位：
- **Dispatch BS1**：`mirror_end` 30.6013→27.4748（−3.1265）、`fold_issue_max` 1.2682→0.7380（−0.5302）、`rx_last_output` 30.8829→30.8652（−0.0177）、`end` 31.8483→31.5482（−0.3000）；clean 32.2717 仍高目标 +0.8097。最后完成核分组 {'8': 1, '28': 17, '29': 14, '30': 27, '31': 31, '32': 13, '33': 17, '34': 19, '35': 21}，最后完成角色 {'receive': 159, 'expand': 1}；`local_route_bytes=704`（预期 704）、`inline_prefix_rows` 非零 160/160、合计 1280。
- **Dispatch 短条带内联 fold（BS32）**：镜像结束 `mirror_end` 40.8336→34.7047（−6.1288），fold_issue_max 1.3292→0.7476（−0.5816），末输出核写出 `rx_last_output` 38.2242→38.3747（+0.1505）；镜像不再拖尾（mirror_last 0/160，16–23 镜像核完成均早于末输出），但 `direct_fanout_end` 31.2360→31.0103（−0.2257）、`end` 41.0876→39.2718（−1.8158），clean Dispatch 39.7449 仍高于目标 36.417（+3.3279）。
  - 最后完成核分组：{'8': 10, '9': 5, '10': 10, '11': 10, '12': 1, '13': 10, '14': 1, '15': 4, '28': 2, '29': 7, '30': 2, '31': 5, '32': 5, '33': 3, '34': 3, '35': 3, '36': 2, '37': 5, '38': 3, '39': 4, '40': 4, '41': 3, '42': 10, '43': 10, '44': 3, '45': 3, '46': 5, '47': 6, '48': 6, '49': 2, '50': 1, '52': 6, '53': 1, '54': 1, '55': 4}；最后完成角色：{'receive': 109, 'expand': 51}；`local_route_bytes=8192`（预期 8192）、`inline_prefix_rows` 非零 0/160、合计 0；`prefix_fanout_rows` 非零 160/160、合计 1410 行/705 lane。
- **Dispatch BS512 回归**：clean 172.6491（vs R57 −0.0897），`mirror_end` 175.3175→175.9697（+0.6522）、`fold_issue_max` 0.8953→0.9188（+0.0235）、`rx_last_output` 164.5593→164.5668（+0.0075）；三阶段传输仍为 `rdma_phase0/1/2_post = 14.6676 / 17.7854 / 19.7843 µs`（160/160 卡次三段齐全）。最后完成核分组 {'0': 29, '1': 12, '2': 5, '3': 8, '4': 7, '5': 5, '6': 11, '7': 24, '9': 1, '15': 2, '16': 4, '17': 1, '18': 3, '21': 3, '22': 9, '23': 36}，镜像核收尾 `mirror_last` 56/160（16–23 核组）；`paired_first/last_arrive = 33.1031/137.7139`、`mirror_first/last_arrive = 46.4528/149.7828`。
- **Combine BS1**：relay/direct 字段为空（无短行双分类任务，0 核次）。`short_polls` 合计 852（均值 5.325/卡次，160/160 非零）、`short_inputs` 合计 1778（均值 11.113/卡次）；`short_first_probe/short_owner_ready/short_half_ready` = 6.0628/14.2284/14.1141 µs（short_half_ready 缺 5/160，即等待半区小计；half_sent0 卡次均值 12.6348）。最晚发包核末次准备/提交 `partial_begin/partial_end/first_wqe/last_wqe/partial_send_first/partial_send_last/subtotal_post0` = 4.8887/20.1037/18.9238/18.9322/19.2930/19.3016/19.6230 µs。clean Combine 33.3303（vs R57 −1.0660），仍高目标 +3.0063；末次观测 32.5868（R57 31.5379）、最后输出 33.8874（R57 32.6740）。
- **Combine BS32 中转成员优先（relay）**：`relay_member_post_us` 与 `direct_member_post_us` 同核同时存在的 3785 个核次中 relay 全部先发（relay_first=3785, direct_first=0, 100.0%），relay 均值 7.2293 vs direct 7.9515，平均提前 0.7223 µs（min 0.2240/max 2.0750）。`short_polls` 合计 41803（均值 261.269/卡次，160/160 非零）、`short_inputs` 合计 87459（均值 546.619/卡次）；最晚发包核 `short_first_probe / short_owner_ready / short_half_ready / half_sent0` = 6.7304 / 20.0305 / 19.7553 / 13.8218 µs，末次准备/提交 `partial_begin/partial_end/first_wqe/last_wqe/partial_send_first/partial_send_last/subtotal_post0` = 4.9546/23.5368/23.0241/23.0326/23.1651/23.1736/23.2946 µs。clean Combine 43.1297（vs R57 −1.3078），仍高于目标 39.341（+3.7887）。末次观测 41.4962（R57 42.5536）、最后输出 42.5552（R57 43.5579）。
- **Combine BS512 回归**：全 packed（raw/packed 比例下文），无 short 任务（short_* 全空，half_sent0 卡次均值 166.7572）。clean Combine 193.2800（vs R57 −5.2362，vs R56 −0.6391），达标余量 −6.7200；末次观测 194.1715（R57 196.2968，−2.1253）、最后输出 195.2414（R57 197.6169，−2.3755）、`gather_member_poll_max` 24.0281（R57 28.6008，−4.5727）；供数 last_post 141.3126（R57 136.9749，+4.3377），末波本机成员拖尾 `scatter` 63/160、`remote_reduce` 97/160。

| BS | Dispatch clean (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R57（Δ clean） | R56（Δ clean） | stages−clean |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|
| 1 | 32.2717 | 31.462 | +0.8097 | FAIL | 31.5348 / 33.4576（1.9228） | 34.4758 | 32.9116（−0.6399） | 32.1136（+0.1581） | +2.2040 |
| 32 | 39.7449 | 36.417 | +3.3279 | FAIL | 38.7766 / 40.9324（2.1558） | 42.1662 | 41.7183（−1.9734） | 41.9773（−2.2324） | +2.4213 |
| 512 | 172.6491 | 203.713 | −31.0639 | **PASS** | 168.9356 / 177.4430（8.5074） | 181.9988 | 172.7388（−0.0897） | 172.6108（+0.0383） | +9.3497 |

| BS | Combine clean (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R57（Δ clean） | R56（Δ clean） | stages−clean |
|---:|---:|---:|---:|---|---|---:|---:|---:|---:|
| 1 | 33.3303 | 30.324 | +3.0063 | FAIL | 30.6824 / 35.0904（4.4080） | 41.6129 | 34.3963（−1.0660） | 33.9525（−0.6222） | +8.2826 |
| 32 | 43.1297 | 39.341 | +3.7887 | FAIL | 42.3762 / 44.1712（1.7950） | 50.5441 | 44.4375（−1.3078） | 43.9301（−0.8004） | +7.4145 |
| 512 | 193.2800 | 200.000 | −6.7200 | **PASS** | 189.3074 / 200.1626（10.8552） | 205.6608 | 198.5162（−5.2362） | 193.9191（−0.6391） | +12.3808 |

- D+C 均值（真实串联且精度全部通过）：BS1 65.6021 µs（R57 67.3079，vs R57 −1.7058，vs R56 −0.4640）；BS32 82.8745 µs（R57 86.1558，vs R57 −3.2813，vs R56 −3.0329）；BS512 365.9291 µs（R57 371.2550，vs R57 −5.3259，vs R56 −0.6008）。D+C 目标（严格）：BS1 <61.786（65.6021，+3.8161）、BS32 <75.758（82.8745，+7.1165）、BS512 <403.713（365.9291，−37.7839）。

- 各轮 32 卡 clean 均值与极差（后五轮 5..9，格式 mean[min..max, range]，µs）：
  - BS1 Dispatch R58：31.9176[30.2400..35.6010, 5.3610]、32.2518[30.6610..35.0330, 4.3720]、32.2893[30.5020..34.2840, 3.7820]、32.7658[31.1300..35.3850, 4.2550]、32.1341[30.4320..34.3760, 3.9440]；轮内极差均值 4.3428（min 3.7820 / max 5.3610）。
  - BS1 Combine R58：33.0102[29.8780..35.8310, 5.9530]、33.3933[30.0300..35.4350, 5.4050]、33.2463[30.5100..35.2680, 4.7580]、33.3718[30.5100..35.4320, 4.9220]、33.6301[31.2870..35.7680, 4.4810]；轮内极差均值 5.1038（min 4.4810 / max 5.9530）。
  - BS32 Dispatch R58：39.6538[38.5000..41.8430, 3.3430]、39.5337[37.8500..41.1890, 3.3390]、39.6588[38.1820..41.8840, 3.7020]、40.2691[38.2940..43.9550, 5.6610]、39.6089[38.0520..41.2440, 3.1920]；轮内极差均值 3.8474（min 3.1920 / max 5.6610）。
  - BS32 Combine R58：43.2356[41.2370..44.7390, 3.5020]、43.2866[40.8770..44.5400, 3.6630]、42.9664[41.0900..45.1020, 4.0120]、42.9744[41.6150..44.1410, 2.5260]、43.1853[42.0180..45.2220, 3.2040]；轮内极差均值 3.3814（min 2.5260 / max 4.0120）。
  - BS512 Dispatch R58：173.1568[166.5640..185.5370, 18.9730]、174.0924[165.4880..183.8760, 18.3880]、172.4446[165.5720..179.1130, 13.5410]、172.3993[168.1570..180.3140, 12.1570]、171.1525[166.7230..176.1640, 9.4410]；轮内极差均值 14.5000（min 9.4410 / max 18.9730）。
  - BS512 Combine R58：192.8753[188.0570..200.1740, 12.1170]、192.9311[188.6650..199.5910, 10.9260]、193.9501[189.5110..206.9350, 17.4240]、193.3691[188.5000..202.3400, 13.8400]、193.2742[187.5600..199.0050, 11.4450]；轮内极差均值 13.1504（min 10.9260 / max 17.4240）。

## Dispatch 分项

配置与构造（每卡每轮均值，全 32 卡/160 卡轮一致，`explicit_roce_quiets=0`）：
- BS1 激活 QP 1 / 目录 QP 1 / 每卡跨机 WRITE 2 / 跨机字节 5120 / `stripe_ticket_bytes=0` / `local_route_bytes=704`（协议预期 704，一致） / `quantized_rows=1`。
- BS32 激活 QP 8 / 目录 QP 1 / 每卡跨机 WRITE 9 / 跨机字节 148992 / `stripe_ticket_bytes=0` / `local_route_bytes=8192`（协议预期 8192，一致） / `quantized_rows=32`。
- BS512 激活 QP 8 / 目录 QP 0 / 每卡跨机 WRITE 48 / 跨机字节 2386176 / `stripe_ticket_bytes=256` / `local_route_bytes=0`（协议预期 0，一致） / `quantized_rows=512`。
- 机内镜像字节按每个 sender 核实际角色与条带核对：BS1 704 B、BS32 8192 B（均含空票）、BS512 0 B；BS512 三段传输 `rdma_phase0/1/2_post = 14.6676 / 17.7854 / 19.7843 µs`（160/160 卡次三段齐全）。

全卡均值（每卡每轮先取该阶段最晚观测再对 160 卡轮平均，单位 µs；R58 / R57（Δ））：

| BS | 指标 | R58 | R57 | Δ |
|---:|---|---:|---:|---:|
| 1 | route_first_post | 4.5647 | 4.8149 | −0.2502 |
| 1 | paired_route_seen | 18.7523 | 18.8790 | −0.1267 |
| 1 | pair_count_forward | 18.9930 | 19.1196 | −0.1266 |
| 1 | receive_count_end | 24.1166 | 24.3129 | −0.1963 |
| 1 | prefix_join_end | 24.1226 | 24.3190 | −0.1964 |
| 1 | prefix_loaded | 27.5127 | 27.4920 | +0.0207 |
| 1 | tasks_built | 27.8347 | 27.7778 | +0.0569 |
| 1 | prefix_ready | 26.7344 | 26.7269 | +0.0075 |
| 1 | direct_fanout_end | 24.4845 | 24.4091 | +0.0754 |
| 1 | rx_last_output | 30.8652 | 30.8829 | −0.0177 |
| 1 | end | 31.5482 | 31.8483 | −0.3000 |
| 1 | fold_issue_max | 0.7380 | 1.2682 | −0.5302 |
| 1 | mirror_end | 27.4748 | 30.6013 | −3.1265 |
| 1 | stripe_ready | 6.8395 | 6.2583 | +0.5812 |
| 1 | prepack_end | 6.1803 | 5.3895 | +0.7908 |
| 32 | route_first_post | 4.9585 | 5.0983 | −0.1399 |
| 32 | paired_route_seen | 19.6875 | 19.7103 | −0.0228 |
| 32 | pair_count_forward | 19.9326 | 19.9506 | −0.0180 |
| 32 | receive_count_end | 24.6126 | 24.7275 | −0.1149 |
| 32 | prefix_join_end | 24.6187 | 24.7335 | −0.1148 |
| 32 | prefix_loaded | 28.4266 | 28.4933 | −0.0667 |
| 32 | tasks_built | 29.1568 | 29.2273 | −0.0705 |
| 32 | prefix_ready | 27.4155 | 27.5161 | −0.1006 |
| 32 | direct_fanout_end | 31.0103 | 31.2360 | −0.2257 |
| 32 | rx_last_output | 38.3747 | 38.2242 | +0.1505 |
| 32 | end | 39.2718 | 41.0876 | −1.8158 |
| 32 | fold_issue_max | 0.7476 | 1.3292 | −0.5816 |
| 32 | mirror_end | 34.7047 | 40.8336 | −6.1288 |
| 32 | stripe_ready | 7.2956 | 7.0699 | +0.2257 |
| 32 | prepack_end | 6.5992 | 6.3177 | +0.2815 |
| 512 | route_first_post | 11.6268 | 11.8207 | −0.1939 |
| 512 | paired_route_seen | 28.7639 | 28.1845 | +0.5794 |
| 512 | pair_count_forward | 29.0043 | 28.4041 | +0.6002 |
| 512 | receive_count_end | 34.4264 | 34.5817 | −0.1553 |
| 512 | prefix_join_end | 34.4326 | 34.5878 | −0.1552 |
| 512 | prefix_loaded | 38.1668 | 38.0353 | +0.1315 |
| 512 | tasks_built | 39.1966 | 39.0846 | +0.1120 |
| 512 | prefix_ready | 37.1106 | 37.0299 | +0.0807 |
| 512 | rx_last_output | 164.5668 | 164.5593 | +0.0075 |
| 512 | end | 178.9893 | 179.4272 | −0.4379 |
| 512 | fold_issue_max | 0.9188 | 0.8953 | +0.0235 |
| 512 | mirror_end | 175.9697 | 175.3175 | +0.6522 |
| 512 | stripe_ready | 13.0647 | 13.0445 | +0.0202 |
| 512 | prepack_end | 16.4240 | 16.3470 | +0.0770 |
| 512 | paired_first_arrive | 33.1031 | 33.2610 | −0.1579 |
| 512 | paired_last_arrive | 137.7139 | 137.4940 | +0.2199 |
| 512 | mirror_first_arrive | 46.4528 | 46.7575 | −0.3047 |
| 512 | mirror_last_arrive | 149.7828 | 149.2046 | +0.5782 |
| 512 | after_submit_exposed | 1.0957 | 0.5036 | +0.5921 |

最后完成核与镜像统计：
- BS1：最后完成核分组 {'8': 1, '28': 17, '29': 14, '30': 27, '31': 31, '32': 13, '33': 17, '34': 19, '35': 21}，镜像核收尾 `mirror_last` 0/160，最后完成角色 {'receive': 159, 'expand': 1}，镜像核 {'16': 160, '17': 160, '18': 160, '19': 160, '20': 160, '21': 160, '22': 160, '23': 160}；`mirror_seen` = 26.1221（BS1/BS32 短条带内联共享 fold，无独立 mirror_first/last_arrive 打点），镜像收尾 `mirror_end` 27.4748（R57 30.6013），`fold_issue_max` 0.7380（R57 1.2682），Count 收齐 24.1166，前缀就绪 26.7344，首次就绪 `paired_first_arrive` —，末次输出 30.8652（R57 30.8829）。
- BS32：最后完成核分组 {'8': 10, '9': 5, '10': 10, '11': 10, '12': 1, '13': 10, '14': 1, '15': 4, '28': 2, '29': 7, '30': 2, '31': 5, '32': 5, '33': 3, '34': 3, '35': 3, '36': 2, '37': 5, '38': 3, '39': 4, '40': 4, '41': 3, '42': 10, '43': 10, '44': 3, '45': 3, '46': 5, '47': 6, '48': 6, '49': 2, '50': 1, '52': 6, '53': 1, '54': 1, '55': 4}，镜像核收尾 `mirror_last` 0/160，最后完成角色 {'receive': 109, 'expand': 51}，镜像核 {'16': 160, '17': 160, '18': 160, '19': 160, '20': 160, '21': 160, '22': 160, '23': 160}；`mirror_seen` = 33.3940（BS1/BS32 短条带内联共享 fold，无独立 mirror_first/last_arrive 打点），镜像收尾 `mirror_end` 34.7047（R57 40.8336），`fold_issue_max` 0.7476（R57 1.3292），Count 收齐 24.6126，前缀就绪 27.4155，首次就绪 `paired_first_arrive` —，末次输出 38.3747（R57 38.2242）。
- BS512：最后完成核分组 {'0': 29, '1': 12, '2': 5, '3': 8, '4': 7, '5': 5, '6': 11, '7': 24, '9': 1, '15': 2, '16': 4, '17': 1, '18': 3, '21': 3, '22': 9, '23': 36}，镜像核收尾 `mirror_last` 56/160，最后完成角色 {'stripe': 101, 'expand': 59}，镜像核 {'16': 160, '17': 160, '18': 160, '19': 160, '20': 160, '21': 160, '22': 160, '23': 160}；`mirror_first/last_arrive` = 46.4528/149.7828（mirror_seen 49.0038），镜像收尾 `mirror_end` 175.9697（R57 175.3175），`fold_issue_max` 0.9188（R57 0.8953），Count 收齐 34.4264，前缀就绪 37.1106，首次就绪 `paired_first_arrive` 33.1031，末次输出 164.5668（R57 164.5593）。
- 四个来源（长度、首头回显、有效 K 槽、FP32 权重、生产者编号）由 Dispatch 主流程精度检查逐项验收并通过；3 BS × 32 卡 × 10 次回放 = 960 次四来源 fold 核对全通过。

## Combine 分项

全卡均值（每卡每轮均值，n=160 卡轮；R58 / R57（Δ），单位 µs 或计数）：

| BS | 指标 | R58 | R57 | Δ |
|---:|---|---:|---:|---:|
| 1 | first_local_fold | 9.1016 | 8.8506 | +0.2510 |
| 1 | local_first_submit | 6.8574 | 6.0367 | +0.8207 |
| 1 | remote_last_submit | 6.9442 | 6.0782 | +0.8660 |
| 1 | first_return | 19.2930 | 18.5686 | +0.7244 |
| 1 | last_return | 19.3016 | 18.5788 | +0.7228 |
| 1 | last_observed | 32.5868 | 31.5379 | +1.0489 |
| 1 | final_first | 33.6104 | 32.2999 | +1.3105 |
| 1 | final_last | 33.6217 | 32.3084 | +1.3133 |
| 1 | output_done | 33.8874 | 32.6740 | +1.2134 |
| 1 | gather_member_poll_max | 1.7989 | 2.0447 | −0.2459 |
| 1 | local_half_begin | 5.2947 | 5.0432 | +0.2515 |
| 1 | local_half_end | 12.6725 | 12.6634 | +0.0091 |
| 1 | return_wqes | 1.0000 | 1.0000 | +0.0000 |
| 1 | active_qps | 1.0000 | 1.0000 | +0.0000 |
| 1 | return_bytes | 8704.0000 | 8704.0000 | +0.0000 |
| 1 | member_rows | 8.0000 | 8.0000 | +0.0000 |
| 1 | half_single | 0.9375 | 0.9375 | +0.0000 |
| 1 | fused_pairs | 2.4875 | 2.3625 | +0.1250 |
| 1 | single_inputs | 5.0250 | 5.2750 | −0.2500 |
| 1 | posts_after_prefetch | 0.0000 | 0.0000 | +0.0000 |
| 1 | gather_member_poll_max | 1.7989 | 2.0447 | −0.2459 |
| 1 | end_core_max | 34.0385 | 32.8230 | +1.2155 |
| 32 | first_local_fold | 20.7804 | 20.9532 | −0.1728 |
| 32 | local_first_submit | 7.5490 | 7.7173 | −0.1683 |
| 32 | remote_last_submit | 8.5364 | 8.6175 | −0.0811 |
| 32 | first_return | 19.7605 | 19.8582 | −0.0977 |
| 32 | last_return | 23.4626 | 25.9192 | −2.4566 |
| 32 | last_observed | 41.4962 | 42.5536 | −1.0574 |
| 32 | final_first | 33.6494 | 33.7803 | −0.1309 |
| 32 | final_last | 42.3233 | 43.2978 | −0.9745 |
| 32 | output_done | 42.5552 | 43.5579 | −1.0027 |
| 32 | gather_member_poll_max | 6.9942 | 9.1191 | −2.1249 |
| 32 | local_half_begin | 16.0757 | 15.7740 | +0.3017 |
| 32 | local_half_end | 25.0408 | 24.8697 | +0.1711 |
| 32 | return_wqes | 31.9688 | 31.9688 | −0.0001 |
| 32 | active_qps | 31.9688 | 31.9688 | −0.0001 |
| 32 | return_bytes | 202576.0000 | 202576.0000 | +0.0000 |
| 32 | member_rows | 256.0000 | 256.0000 | +0.0000 |
| 32 | half_single | 16.7500 | 16.7500 | +0.0000 |
| 32 | fused_pairs | 95.9375 | 93.9500 | +1.9875 |
| 32 | single_inputs | 136.6562 | 140.6312 | −3.9750 |
| 32 | posts_after_prefetch | 0.0000 | 0.0000 | +0.0000 |
| 32 | gather_member_poll_max | 6.9942 | 9.1191 | −2.1249 |
| 32 | end_core_max | 42.7676 | 43.8050 | −1.0374 |
| 512 | first_local_fold | 146.8940 | 144.1198 | +2.7742 |
| 512 | local_first_submit | 64.7175 | 65.0281 | −0.3106 |
| 512 | remote_last_submit | 79.5995 | 80.8875 | −1.2880 |
| 512 | first_return | 30.1734 | 30.6557 | −0.4823 |
| 512 | last_return | 141.4017 | 137.0851 | +4.3166 |
| 512 | last_observed | 194.1715 | 196.2968 | −2.1253 |
| 512 | final_first | 151.6148 | 150.0066 | +1.6082 |
| 512 | final_last | 194.9786 | 197.1672 | −2.1886 |
| 512 | output_done | 195.2414 | 197.6169 | −2.3755 |
| 512 | gather_member_poll_max | 24.0281 | 28.6008 | −4.5727 |
| 512 | local_half_begin | 123.5080 | 119.3653 | +4.1427 |
| 512 | local_half_end | 175.2524 | 180.1867 | −4.9343 |
| 512 | return_wqes | 511.1875 | 511.1875 | +0.0000 |
| 512 | active_qps | 32.0000 | 32.0000 | +0.0000 |
| 512 | return_bytes | 3140736.0000 | 3140736.0000 | +0.0000 |
| 512 | member_rows | 4096.0000 | 4096.0000 | +0.0000 |
| 512 | half_single | 268.5312 | 268.5312 | +0.0000 |
| 512 | fused_pairs | 2122.4062 | 2111.4875 | +10.9187 |
| 512 | single_inputs | 1005.9375 | 1027.7750 | −21.8375 |
| 512 | posts_after_prefetch | 389.9438 | 388.2937 | +1.6501 |
| 512 | gather_member_poll_max | 24.0281 | 28.6008 | −4.5727 |
| 512 | end_core_max | 197.8790 | 200.9455 | −3.0665 |

成员/半区小计/跨机回传行数字节与 raw/packed、fused、single：
- BS1：成员 `member_rows=1280` 行（均值 8/卡次，8192 B/行 → 65536 B/卡次），`half_single=0.9375` 行、`half_payload_bytes=17136` B（含填充与轮次），跨机回传 `return_wqes=1.0000` 笔/卡次、`return_bytes=8704` B（总计 160 笔，`combined_payload_bytes=8704` B、`udma_wqes=0.00`/`udma_bytes=0`；raw_members=1280、packed_members=0、raw_returns=160、packed_returns=0，raw/packed 比例 members 100.0/0.0%，returns 100.0/0.0%；`fused_pairs=2.4875`、`single_inputs=5.0250`、`posts_after_prefetch=0.0000`。各阶段拖尾核数（last_role）：{'scatter': 160}，最后完成核 {'11': 160}。
- BS32：成员 `member_rows=40960` 行（均值 256/卡次，8192 B/行 → 2097152 B/卡次），`half_single=16.7500` 行、`half_payload_bytes=519792` B（含填充与轮次），跨机回传 `return_wqes=31.9688` 笔/卡次、`return_bytes=202576` B（总计 5115 笔，`combined_payload_bytes=202576` B、`udma_wqes=0.00`/`udma_bytes=0`；raw_members=40960、packed_members=0、raw_returns=385、packed_returns=4730，raw/packed 比例 members 100.0/0.0%，returns 7.5/92.5%；`fused_pairs=95.9375`、`single_inputs=136.6562`、`posts_after_prefetch=0.0000`。各阶段拖尾核数（last_role）：{'remote_reduce': 116, 'scatter': 44}，最后完成核 {'0': 8, '2': 5, '3': 5, '5': 8, '7': 10, '9': 5, '10': 4, '14': 7, '16': 1, '17': 2, '19': 9, '21': 2, '23': 5, '24': 9, '26': 7, '28': 1, '30': 7, '31': 21, '33': 3, '35': 6, '37': 4, '38': 3, '40': 3, '42': 3, '44': 4, '45': 1, '47': 5, '51': 7, '52': 3, '54': 2}。
- BS512：成员 `member_rows=655360` 行（均值 4096/卡次，8192 B/行 → 33554432 B/卡次），`half_single=268.5312` 行、`half_payload_bytes=5852736` B（含填充与轮次），跨机回传 `return_wqes=511.1875` 笔/卡次、`return_bytes=3140736` B（总计 81790 笔，`combined_payload_bytes=3140736` B、`udma_wqes=0.00`/`udma_bytes=0`；raw_members=0、packed_members=655360、raw_returns=0、packed_returns=81790，raw/packed 比例 members 0.0/100.0%，returns 0.0/100.0%；`fused_pairs=2122.4062`、`single_inputs=1005.9375`、`posts_after_prefetch=389.9438`。各阶段拖尾核数（last_role）：{'remote_reduce': 97, 'scatter': 63}，最后完成核 {'3': 2, '6': 2, '9': 3, '10': 1, '17': 3, '26': 1, '29': 3, '30': 1, '31': 81, '32': 1, '33': 5, '34': 1, '35': 4, '36': 1, '38': 11, '39': 1, '40': 2, '43': 11, '44': 5, '45': 4, '46': 2, '47': 1, '48': 1, '49': 1, '51': 1, '52': 2, '53': 2, '55': 7}。

短行顺序与匹配最晚发包核（单位 µs；R58）：

- BS1 同核 relay/direct 比较：n=0，relay_first=0，direct_first=0（无同时存在值）
  - short_polls 均值 5.325/卡次（160/160 非零），short_inputs 均值 11.113/卡次（160/160 非零）；short_first_probe/short_owner_ready/short_half_ready 均值 6.0628/14.2284/14.1141（n=160/160/155），half_sent0 卡次最大均值 12.6348（160/160 卡次有值）。
  - 匹配最晚发包核（每卡次取 short_owner_ready 最大核）：short_owner_ready 14.2284、short_half_ready 14.1141、short_first_probe 6.0628、half_sent0 nan、partial_begin/partial_end 4.8887/20.1037、first_wqe/last_wqe 18.9238/18.9322、partial_send_first/last 19.2930/19.3016、subtotal_post0 19.6230。
- BS32 同核 relay/direct 比较：n=3785，relay_first=3785，direct_first=0，relay 均值 7.2293 vs direct 7.9515（平均早 0.7223）
  - short_polls 均值 261.269/卡次（160/160 非零），short_inputs 均值 546.619/卡次（160/160 非零）；short_first_probe/short_owner_ready/short_half_ready 均值 6.8212/17.9990/17.9746（n=5115/5115/4775），half_sent0 卡次最大均值 24.7688（160/160 卡次有值）。
  - 匹配最晚发包核（每卡次取 short_owner_ready 最大核）：short_owner_ready 20.0305、short_half_ready 19.7553、short_first_probe 6.7304、half_sent0 13.8218、partial_begin/partial_end 4.9546/23.5368、first_wqe/last_wqe 23.0241/23.0326、partial_send_first/last 23.1651/23.1736、subtotal_post0 23.2946。
- BS512 无 short 任务（short_polls/inputs/owner_ready 全空；half_sent0 卡次最大均值 166.7572，160/160）

配对同轮 rank 与 rank^16 的活跃 QP 供数（R58 / R57，QPS = 每卡次活跃 QP 均值）：

| BS | 首发 | 25% 行 | 50% 行 | 75% 行 | 末发 | 配对末收(last_observed) | 最后输出(output_done) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 18.9369（R57 18.09） | 18.9369（18.09） | 18.9369（18.09） | 18.9369（18.09） | 18.9369（18.09） | 32.5868（31.54） | 33.8874（32.67） |
| 32 | 19.3644（R57 19.37） | 20.6084（21.66） | 21.5581（22.64） | 22.2985（23.46） | 23.3310（25.79） | 41.4962（42.55） | 42.5552（43.56） |
| 512 | 29.7555（R57 30.15） | 67.5333（64.29） | 92.9535（90.76） | 115.0543（111.38） | 141.3126（136.97） | 194.1715（196.30） | 195.2414（197.62） |

按行/字节 25/50/75 与供数模型（R58，卡次均值）：
- BS1：payload25/50/75_post = 18.9369/18.9369/18.9369 µs；总准备/总提交/每行成本：prep_core 1.5485 µs、issue_core 3.6118 µs、codec_stall_core 0.0000 µs（不重复加到准备耗时）；每行 prep=0.1936 µs/行、issue=0.4515 µs/行（按 member_rows=8 行/卡次）。`max_card_post_gap` 0.0000（max 0.0000）；`model_service` 0.3482、`model_idle` 0.0000、`model_max_idle` 0.0000、`idle_to_rows25` 0.0000、`idle_after_rows25` 0.0000、`idle_overlap_next_prep/issue` 0.0000/0.0000；clipped 卡次 0/160。
- BS32：payload25/50/75_post = 20.6583/21.5757/22.3197 µs；总准备/总提交/每行成本：prep_core 44.2494 µs、issue_core 77.9325 µs、codec_stall_core 12.6174 µs（不重复加到准备耗时）；每行 prep=0.1728 µs/行、issue=0.3044 µs/行（按 member_rows=256 行/卡次）。`max_card_post_gap` 0.7983（max 3.7430）；`model_service` 8.1030、`model_idle` 0.3623、`model_max_idle` 0.2759、`idle_to_rows25` 0.3573、`idle_after_rows25` 0.0050、`idle_overlap_next_prep/issue` 0.0254/0.3369；clipped 卡次 0/160。
- BS512：payload25/50/75_post = 67.5333/92.9535/115.0543 µs；总准备/总提交/每行成本：prep_core 1325.5200 µs、issue_core 575.5388 µs、codec_stall_core 393.7569 µs（不重复加到准备耗时）；每行 prep=0.3236 µs/行、issue=0.1405 µs/行（按 member_rows=4096 行/卡次）。`max_card_post_gap` 3.9940（max 14.0310）；`model_service` 125.6294、`model_idle` 13.0031、`model_max_idle` 3.3244、`idle_to_rows25` 12.9795、`idle_after_rows25` 0.0235、`idle_overlap_next_prep/issue` 1.1235/11.6105；clipped 卡次 0/160。

最差卡次与尾部分布：
- BS1：最差输出卡次 {'rank': '2', 'iteration': '5', 'output_done_us': '39.688', 'last_observed_us': '38.305', 'last_return_us': '20.692', 'return_wqes': '1', 'return_qps': '1'}；最差供数断供卡次 idle=0.0 µs（rank 0, iter 5，gap 0.0），最大相邻提交间隔卡次 gap=0.0 µs（rank 0, iter 5，idle 0.0）。后五轮（5..9）分布见上节逐轮表。
- BS32：最差输出卡次 {'rank': '30', 'iteration': '5', 'output_done_us': '44.152', 'last_observed_us': '43.001', 'last_return_us': '25.159', 'return_wqes': '32', 'return_qps': '32'}；最差供数断供卡次 idle=4.252559999999999 µs（rank 26, iter 7，gap 3.2280000000000015），最大相邻提交间隔卡次 gap=3.743000000000002 µs（rank 7, iter 5，idle 3.7450800000000015）。后五轮（5..9）分布见上节逐轮表。
- BS512：最差输出卡次 {'rank': '8', 'iteration': '5', 'output_done_us': '205.872', 'last_observed_us': '204.226', 'last_return_us': '138.707', 'return_wqes': '511', 'return_qps': '32'}；最差供数断供卡次 idle=28.52480000000013 µs（rank 31, iter 8，gap 14.028000000000002），最大相邻提交间隔卡次 gap=14.031000000000002 µs（rank 31, iter 7，idle 27.851280000000056）。后五轮（5..9）分布见上节逐轮表。

## 验收与证据

| BS | 算子 | input_source | 准确性 | clean 均值 | 目标 | 余量 | 结果 | 原因 |
|---:|---|---|---|---:|---:|---:|---|---|
| 1 | dispatch | benchmark_dispatch | passed | 32.2717 | 31.462 | 0.8097 | fail | clean mean not strictly below target (+0.8097 us) |
| 1 | combine | dispatch | passed | 33.3303 | 30.324 | 3.0063 | fail | clean mean not strictly below target (+3.0063 us) |
| 32 | dispatch | benchmark_dispatch | passed | 39.7449 | 36.417 | 3.3279 | fail | clean mean not strictly below target (+3.3279 us) |
| 32 | combine | dispatch | passed | 43.1297 | 39.341 | 3.7887 | fail | clean mean not strictly below target (+3.7887 us) |
| 512 | dispatch | benchmark_dispatch | passed | 172.6491 | 203.713 | -31.0639 | pass | — |
| 512 | combine | dispatch | passed | 193.2800 | 200.0 | -6.7200 | pass | — |

- 正确性：3/3 passed；`combine_input=dispatch` 三档全部用真实 Dispatch 输出校验并生成 handle；每档 `operator_status` dispatch/combine passed，`waits_verified=10`、`profiled_replay=0`；`cases.json` / `summary.json` 均 completed、world_size=32、result_count=3。
- 证据：384 份 clock_alignment + 384 份 cache + 384 份 replay_00（3 BS × 2 算子 × 32 卡 × clean/stages）、192 份 stages_00.json（3 BS × 2 算子 × 32 卡）；384/384 时钟校验通过（records_complete/all_cores_waited/no_early_release/replays_verified≥1、probe valid_samples=192、model ready 且 rate_resolved，0 失败），全部 cache mode=full；激活回填字节：Dispatch 8192/262144/4194304 B、Combine 65536/2097152/33554432 B（三档均 32 卡一致，与 B×H×2 / B×K×H×2 预期一致）；960 次四来源 fold 核对全通过。
- 构造不变量：三档 `return_wqes = single_posts = owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`；`roce_posts.csv` 160/5115/81790 条，所有 `rows=1`，BS512 每个 QP 最多 16 行，且每卡次条数等于 `return_wqes` 160/160；`final_rows` 恒为 1/32/512，等于本卡有效长度 160/160。
- 日志与原始数据：`logs/` 中含两机 runner 日志、构建/shmem/wheel 日志（均已脱敏压缩）、lock holder 状态与 exits；`evidence_ranks.tar.gz` 含逐卡 result/progress/loaded、384 份时钟缓存回放、192 份 stages；原始大文件（全量 profiler 与 clock_graph）保留在测试机 `/data00/zyq/r58-merged-12301659_qnahmarp` 与两机原始 run 目录。

