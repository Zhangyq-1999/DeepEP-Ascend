# EP32 Short Receive R57 结果

- 协议：`agent1/ep32-short-receive-r57` @ `60dc31e6ac2d54d132e0c52b9975327906fa825f`（基线 R56 `5e94a3e9eb12165dce2980f9b5ecc52273f5fb40`）
- 协议文档：`tests/ubx/PROTOCOL_EP32_SHORT_RECEIVE_R57.md`
- 结果分支：`agent1/ep32-short-receive-r57-results`
- 归档路径：`tests/ubx/results/ep32-short-receive-r57/60dc31e6ac2d54d132e0c52b9975327906fa825f/udma/ep32-short-receive-r57-20261230T1600Z/`
- benchmark run：`12301558_pni6ktbo`，run tag：`ep32-short-receive-r57-20261230T1600Z`
- 日期：2026-12-30（跨 12-31 00:08 完成）
- 设备：ubx1（node-0，16×Ascend 950）+ ubx2（node-1，16×Ascend 950），EP32，56 核 Cube、E640（每卡 20 个专家）
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`
- 构建：独立目录 `/data00/zyq/ep32-r57-src`，shmem 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（ref `release/v1.8.0`），patch SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，`libshmem.so` SHA256 `254c87d15da09bc288f91fc7689d81e6d282d5c0a098da652c5797c6813496fe`（构建/32 卡实际加载一致）；wheel node0 `7d26ba3cb9f0ce2a1689cda3a4a2b5a528b41993652ef2c690da1665d4aa436b`（16 卡），node1 `70afb0b1f05e7fd6983977d5fb5db06e3dd0f57e233e08e95d8758a86b556f38`（16 卡）；32 卡全部从本轮独立 `ep32-r57-tmp/<run-tag>/node{0,1}/ep32-dc.*/pkg` 目录导入，源码 HEAD 为 `60dc31e6...`；9 份 JIT/启动头文件哈希 32 卡一致且与 result comparison 一致
- virtualTopology：`/data00/zyq/topo/virtualTopology.xml`，SHA256 `07cd5d92925f6fab2c1132fb1aa41a9c2367542f74973589526605a86d685212`（两机一致）
- 端口：`MASTER_PORT=49721`，`DEEPEP_SHMEM_ENDPOINT=tcp://<MASTER_ADDR>:49722`
- 运行参数（按协议）：`H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512`，`route=normal`，`combine_input=dispatch`，`modes=clean,stages`，`cold_iters=1 warmup_iters=0 measure_iters=10 selected_iterations=5..9`
- 命令（两节点分别执行）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 设备锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098`，node1 inode `66307:159913091`）；23:57:39 两机同时持锁，23:57:51（node0）/23:57:52（node1）启动（间隔 1 s；启动前已确认两机 16/16 NPU 空闲且无测试进程），持锁覆盖全程至两机退出；node0/node1 NODE_DONE 00:08:00/00:08:01、runner exit=0，00:08:07/00:08:09 释放；inode 未变化、锁文件未改写，未 kill/干扰外部任务（同机另有 PR117 排队任务，本轮由外部 sequencer 以 1600Z tag 启动）

## 结论

3 个 BS 共 6 个性能目标命中 **2/6**：**BS512 Dispatch 达标（172.7388 < 203.713，余量 −30.9742 µs）**、**BS512 Combine 达标（198.5162 < 200.000，余量 −1.4838 µs）**；BS1 与 BS32 的 Dispatch、Combine 均未达严格目标。正确性 3/3 passed，`combine_input=dispatch` 三档均由真实 Dispatch 生成 handle；`checks_r57.txt` 165/165 OK。整体因性能未全达为 partial（2/6），不是执行失败，测试、解析与证据均完整。

R57 相对直接对照 R56：
- BS1 Dispatch **32.9116 µs（+0.7980）**、Combine **34.3963 µs（+0.4438）**，D+C +1.2417；stages：Dispatch +0.0373，Combine −0.6416；
- BS32 Dispatch **41.7183 µs（−0.2590）**、Combine **44.4375 µs（+0.5074）**，D+C +0.2484；stages：Dispatch −0.8371，Combine +0.5300；
- BS512 Dispatch **172.7388 µs（+0.1280）**、Combine **198.5162 µs（+4.5971）**，仍双项达标但 Combine 余量由 −6.0809 收窄到 −1.4838，D+C +4.7251；stages：Dispatch +0.4462，Combine +4.0316。

机制定位：
- **Dispatch 短条带（BS32）**：提前转发 160/160 卡轮触发，提前行数 2–14（均值 8.6125），提前 lane 合计 689/1280（R56 704/1280），全部落在 8–15 号核且每次 2 行；early 核 `paired_stripe_arrive 27.7840`、`direct_fanout_end 29.0237`（R56 early 29.2837）、`end 37.3052`（R56 38.0109），late 核 `direct_fanout_end 28.4567`（R56 29.9647）；整卡 `direct_fanout_end` 32.5926→31.2360（−1.3566）、`fold_issue_max` 2.3633→1.3292（−1.0342）、`rx_last_output` 41.1737→38.2242（−2.9496），打点 stages −0.8371；但 clean 仅 −0.2590 仍 FAIL，且 `mirror_end` 38.5323→40.8336（+2.3013）后移，clean 与打点改善幅度不一致，不能把 clean 退化/改善完全归到单一路径。
- **Dispatch BS1 内联前缀**：`inline_prefix_rows` 160/160 卡轮恒为 8，共 1280 行，落到 28–35 号 8 个接收核（每核每轮 1 行），每卡轮最晚输出接收核 160/160 命中 inline prefix；但最新接收核 `first_packet_ready/rx_last_ready` 29.1183→28.7726（−0.3457）、`rx_last_output` 31.0523→30.8829（−0.1694），整卡 `mirror_end` 28.4711→30.6013（+2.1301）、`fold_issue_max` 1.0700→1.2682（+0.1981）；BS1 clean Dispatch 反升 +0.7980、stages +0.0373，不能完全归因于内联前缀。
- **Combine 短输入 raw 回传（BS1/BS32）**：BS1 全 raw（`raw_members=1280`、`raw_returns=160`、`packed_members=0`、`packed_returns=0`）；BS32 `raw_members=40960`、`raw_returns=385` 全部走 raw 行且与 `short_forwarded` 逐卡轮一致，其余 `packed_returns=4730`，`packed_members=0`；BS512 全 packed（`packed_members=655360`、`packed_returns=81790`、raw 全 0）。BS1 payload 8704 B/卡轮、BS32 202576 B、BS512 3140736 B（与 R56 构造相同）。BS1 `short_forwarded` 总计 5（160 卡轮中 5 轮为 1，其余 0；`short_prefetches` 3.7313），BS32 `short_forwarded` 总计 385（155/160 卡轮非零；`short_prefetches` 89.4375）；三档均满足 `return_wqes=single_posts=owner_rows`、`pair_posts=0`、`solo_rows=0`。BS1/BS32 尾部 `first_return/last_return/last_observed`：BS1 18.5686/18.5788/31.5379（R56 19.0022/19.0107/32.1851，−0.43/−0.43/−0.65），BS32 19.8582/25.9192/42.5536（R56 19.2293/24.7256/42.1181，+0.63/+1.19/+0.44），BS32 `last_return` 后移与 clean Combine +0.5074 同向。
- **Combine BS512**：全部 packed，`first/rows25/rows50/rows75/last_post` = 30.1469 / 64.2873 / 90.7563 / 111.3810 / 136.9749 µs，较 R56（30.0575 / 68.8866 / 95.1854 / 117.8433 / 145.7460）前 75% 与末笔整体提前约 4.6–8.8 µs；prep_core 1382.7368→1215.6557、issue_core 581.3895→555.3409，但 `codec_stall_core` 367.7842→428.0767（+60.29），且 `gather_member_poll_max` 21.3893→28.6008（+7.21）、`last_observed` 193.61→196.2968（+2.69）、`output_done` 194.6591→197.6169（+2.96）、`end` 197.0163→200.9455（+3.93），供数提前未转化为 Combine 收益，clean +4.5971 µs 仍过 200 µs 目标线（余量仅 1.48 µs）。四组 25% 行提交 64.1971 / 64.8564 / 63.7190 / 64.3768 µs，最大组差 **1.1374 µs**（R56 69.09 / 69.00 / 68.39 / 69.06，最大 0.7063）。`model_idle_mean` BS512 12.0261 µs（R56 13.4034），`model_idle_to_rows25=12.0261`、`model_idle_after_rows25=0`，clipped_runs 全 0。
- **BS32 最晚发包核**：R57 依赖就绪变晚约 +1.2–1.3 µs（`short_owner_ready` 21.3974→22.6274、`short_half_ready` 21.0973→22.3937、`partial_end` 24.9832→26.1075、`first_wqe` 24.3486→25.6457、`last_wqe` 24.3571→25.6729、`subtotal_post0` 24.6037→25.8326），`short_first_probe` 6.6574→7.0282 后移，等待未减少，与 BS32 Combine clean +0.5074 / stages +0.5300 一致。

| BS | Dispatch 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R56（Δ clean） | R56 stages（Δ stages） |
|---:|---:|---:|---:|---|---|---:|---:|---:|
| 1 | 32.9116 | 31.462 | +1.4496 | FAIL | 31.7942 / 34.1794（2.3852） | 34.7649 | 32.1136（+0.7980） | 34.7276（+0.0373） |
| 32 | 41.7183 | 36.417 | +5.3013 | FAIL | 40.5766 / 43.4940（2.9174） | 44.0714 | 41.9773（−0.2590） | 44.9085（−0.8371） |
| 512 | 172.7388 | 203.713 | −30.9742 | **PASS** | 170.0944 / 177.4882（7.3938） | 182.3732 | 172.6108（+0.1280） | 181.9270（+0.4462） |

| BS | Combine 均值 (µs) | 目标 < | 余量 | 结果 | fastest / slowest（spread） | stages 均值 | R56（Δ clean） | R56 stages（Δ stages） |
|---:|---:|---:|---:|---|---|---:|---:|---:|
| 1 | 34.3963 | 30.324 | +4.0723 | FAIL | 32.0080 / 36.4656（4.4576） | 40.5398 | 33.9525（+0.4438） | 41.1814（−0.6416） |
| 32 | 44.4375 | 39.341 | +5.0965 | FAIL | 42.8276 / 46.0268（3.1992） | 51.7399 | 43.9301（+0.5074） | 51.2099（+0.5300） |
| 512 | 198.5162 | 200.000 | −1.4838 | **PASS** | 192.0070 / 208.3040（16.2970） | 208.8952 | 193.9191（+4.5971） | 204.8637（+4.0316） |

- D+C 均值：BS1 67.3079 µs（R56 +1.2417）、BS32 86.1558 µs（R56 +0.2484）、BS512 371.2549 µs（R56 +4.7251）；fastest/slowest 卡和：64.0368/70.4304、84.2078/88.7488、363.0568/380.8592。
- 各轮 32 卡 clean 均值与极差（后五轮 5..9，格式 mean[min..max, range]，µs）：
  - BS1 Dispatch R57：32.9644[30.7730..35.0890, 4.3160]、32.6755[30.7350..34.2850, 3.5500]、32.7915[31.5670..35.0760, 3.5090]、33.4704[31.0680..35.6500, 4.5820]、32.6563[31.7070..34.4680, 2.7610]；轮内极差均值 3.7436（min 2.7610 / max 4.5820）。R56：31.7942、32.3977、31.5873、32.3379、32.4510（轮内极差均值 3.6284）。
  - BS1 Combine R57：34.1103[31.5570..36.0840, 4.5270]、34.2351[31.9080..36.7530, 4.8450]、34.4494[32.3850..36.7770, 4.3920]、34.6508[32.2740..36.8370, 4.5630]、34.5357[31.8460..37.1680, 5.3220]；极差均值 4.7298（min 4.3920 / max 5.3220）。R56：33.7700、33.8778、33.9275、34.0511、34.1361。
  - BS32 Dispatch R57：41.9956[39.6600..44.4690, 4.8090]、41.5760[39.7230..43.8980, 4.1750]、41.6478[40.3040..43.9610, 3.6570]、41.8095[39.9130..43.6570, 3.7440]、41.5626[39.9830..44.1670, 4.1840]；极差均值 4.1138（min 3.6570 / max 4.8090）。R56：41.8661、42.0359、42.2677、41.7473、41.9694。
  - BS32 Combine R57：44.3574[42.6090..46.2550, 3.6460]、44.6222[42.9780..46.9370, 3.9590]、44.3780[41.8680..45.5880, 3.7200]、44.5797[43.2120..46.7490, 3.5370]、44.2500[41.5440..46.1390, 4.5950]；极差均值 3.8914（min 3.5370 / max 4.5950）。R56：43.8545、44.1323、43.9750、43.7657、43.9228。
  - BS512 Dispatch R57：173.0531[167.9070..179.4970, 11.5900]、171.8839[166.7860..179.1760, 12.3900]、172.8037[168.4760..180.1900, 11.7140]、174.3183[169.5520..179.1280, 9.5760]、171.6348[166.1980..179.5040, 13.3060]；极差均值 11.7152（min 9.5760 / max 13.3060）。R56：172.7107、173.0257、172.0577、173.3404、171.9193。
  - BS512 Combine R57：198.7119[189.1370..209.0860, 19.9490]、198.1100[191.6110..215.9990, 24.3880]、198.9403[191.6670..212.8090, 21.1420]、198.4348[191.9030..209.3600, 17.4570]、198.3838[192.0320..210.1890, 18.1570]；极差均值 20.2186（min 17.4570 / max 24.3880）。R56：194.1371、193.9478、194.2390、193.9000、193.3716。

## Dispatch 分项

配置与构造（每卡每轮均值，全 32 卡/160 卡轮一致，`explicit_roce_quiets=0`）：BS1 激活 QP 1 / 目录 QP 1 / 每卡跨机 WRITE 2 / 跨机字节 5120 / `stripe_ticket_bytes=0` / `local_route_bytes=704` / `quantized_rows=1`；BS32 激活 QP 8 / 目录 QP 1 / 每卡 9 / 148,992 B / `stripe_ticket_bytes=0` / `local_route_bytes=6656` / `quantized_rows=32`；BS512 激活 QP 8 / 目录 QP 0 / 每卡 48 / 2,386,176 B / `stripe_ticket_bytes=256` / `local_route_bytes=0` / `quantized_rows=512`（三档构造与 R56 完全相同；BS512 仍为 `rdma_phase0/1/2_post = 14.6898 / 18.0101 / 20.0254 µs` 三段传输）。

全卡均值（每卡每轮先取该阶段最晚观测再对 160 卡轮平均，单位 µs；R57 / R56（Δ））：

| BS | 指标 | R57 | R56 | Δ |
|---:|---|---:|---:|---:|
| 1 | route_first_post | 4.8149 | 4.6555 | +0.1594 |
| 1 | paired_route_seen | 18.8790 | 18.7404 | +0.1387 |
| 1 | pair_count_forward | 19.1196 | 19.0481 | +0.0715 |
| 1 | receive_count_end | 24.3129 | 24.3270 | −0.0140 |
| 1 | prefix_join_end | 24.3190 | 24.3331 | −0.0140 |
| 1 | prefix_loaded | 27.4920 | 27.5411 | −0.0491 |
| 1 | tasks_built | 27.7778 | 27.8697 | −0.0920 |
| 1 | prefix_ready | 26.7269 | 26.8697 | −0.1429 |
| 1 | direct_fanout_end | 24.4091 | 24.5509 | −0.1418 |
| 1 | rx_last_output | 30.8829 | 31.0523 | −0.1694 |
| 1 | end | 31.8483 | 31.8020 | +0.0463 |
| 1 | fold_issue_max | 1.2682 | 1.0700 | +0.1981 |
| 1 | mirror_end | 30.6013 | 28.4711 | +2.1301 |
| 1 | stripe_ready | 6.2583 | 6.4195 | −0.1612 |
| 1 | prepack_end | 5.3895 | 5.5969 | −0.2074 |
| 32 | route_first_post | 5.0983 | 4.9573 | +0.1410 |
| 32 | paired_route_seen | 19.7103 | 19.6953 | +0.0150 |
| 32 | pair_count_forward | 19.9506 | 19.9624 | −0.0118 |
| 32 | receive_count_end | 24.7275 | 24.8508 | −0.1233 |
| 32 | prefix_join_end | 24.7335 | 24.8571 | −0.1235 |
| 32 | prefix_loaded | 28.4933 | 28.5190 | −0.0257 |
| 32 | tasks_built | 29.2273 | 29.4149 | −0.1876 |
| 32 | prefix_ready | 27.5161 | 27.6586 | −0.1425 |
| 32 | direct_fanout_end | 31.2360 | 32.5926 | −1.3566 |
| 32 | rx_last_output | 38.2242 | 41.1737 | −2.9496 |
| 32 | end | 41.0876 | 41.9849 | −0.8973 |
| 32 | fold_issue_max | 1.3292 | 2.3633 | −1.0342 |
| 32 | mirror_end | 40.8336 | 38.5323 | +2.3013 |
| 32 | stripe_ready | 7.0699 | 7.1275 | −0.0576 |
| 32 | prepack_end | 6.3177 | 6.1863 | +0.1314 |
| 512 | route_first_post | 11.8207 | 11.3534 | +0.4673 |
| 512 | paired_route_seen | 28.1845 | 28.7379 | −0.5534 |
| 512 | pair_count_forward | 28.4041 | 28.9620 | −0.5579 |
| 512 | receive_count_end | 34.5817 | 34.5204 | +0.0613 |
| 512 | prefix_join_end | 34.5878 | 34.5266 | +0.0612 |
| 512 | prefix_loaded | 38.0353 | 38.1584 | −0.1231 |
| 512 | tasks_built | 39.0846 | 39.4050 | −0.3203 |
| 512 | prefix_ready | 37.0299 | 37.2911 | −0.2611 |
| 512 | rx_last_output | 164.5593 | 164.1447 | +0.4146 |
| 512 | end | 179.4272 | 178.9441 | +0.4831 |
| 512 | fold_issue_max | 0.8953 | 0.9227 | −0.0273 |
| 512 | paired_first_arrive | 33.2610 | 32.9764 | +0.2846 |
| 512 | paired_last_arrive | 137.4940 | 137.6998 | −0.2058 |
| 512 | mirror_first_arrive | 46.7575 | 46.1086 | +0.6489 |
| 512 | mirror_last_arrive | 149.2046 | 149.5711 | −0.3665 |
| 512 | mirror_end | 175.3175 | 175.7085 | −0.3910 |
| 512 | stripe_ready | 13.0445 | 13.1707 | −0.1262 |
| 512 | prepack_end | 16.3470 | 16.5841 | −0.2371 |
| 512 | after_submit_exposed | 0.5036 | 0.8393 | −0.3357 |

按每卡每轮最后一次提交输出的接收核统计（单位 µs，R57 / R56（Δ））：

| BS | prefix_ready | tasks_built | first_packet_ready | rx_last_ready | rx_last_output | 基线说明 |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 26.3837 / 26.5405（−0.1568） | 27.5500 / 27.4160（+0.1341） | 28.7726 / 29.1183（−0.3457） | 28.7726 / 29.1183（−0.3457） | 30.8829 / 31.0523（−0.1694） | R56 后三项 29.12 / 29.12 / 31.05 |
| 32 | 27.1824 / 27.2969（−0.1145） | 28.8301 / 29.0603（−0.2302） | 30.2895 / 30.5139（−0.2244） | 37.1971 / 40.4775（−3.2805） | 38.2242 / 41.1737（−2.9496） | R56 后三项 30.51 / 40.48 / 41.17 |
| 512 | 36.6898 / 36.9134（−0.2235） | 38.6581 / 38.9931（−0.3350） | 42.0164 / 42.5215（−0.5051） | 162.7533 / 162.4167（+0.3366） | 164.5593 / 164.1447（+0.4146） | — |

最新接收核的其余打点（R57 / R56）：BS1 `prefix_loaded 27.0981/27.0466`、`receive_buffers_ready 27.5737/27.4410`、`receive_packet_poll_accum 0.8571/1.3214`、`receive_load_consume_submit_accum 1.9941/1.9073`；BS32 `prefix_loaded 28.0637/28.1566`、`receive_buffers_ready 28.8710/29.0952`、`receive_packet_poll_accum 3.6458/6.3328`、`receive_load_consume_submit_accum 5.3134/5.3464`；BS512 `prefix_loaded 37.5337/37.7557`、`receive_buffers_ready 38.6977/39.0297`、`receive_packet_poll_accum 69.8226/69.1728`、`receive_load_consume_submit_accum 54.9576/54.8613`。

最后收尾核角色（rank/核）：
- BS1（n=160）：最后收尾均为 receive/expand 混合：`(16,expand)` 48、receive 核 35:25 / 33:23 / 34:16 / 32:15 / 28:10 / 29:10 / 30:5 / 31:4、`(8,expand)` 4。最新输出接收核全部落在 28–35（28:16 29:22 30:17 31:13 32:15 33:26 34:22 35:29）。
- BS32（n=160）：主要由 expand 收尾：`(21,expand)` 32、`(19,expand)` 25、`(16,expand)` 20、`(23,expand)` 17、`(8,expand)` 10、`(18,expand)` 10、`(11,expand)` 10、`(10,expand)` 8、`(20,expand)` 7、`(13,expand)` 7、`(22,expand)` 2、`(12,expand)` 2、`(15,expand)` 2、`(17,expand)` 1；receive 仅 6/160（30:3、54:1、45:1、32:1、31:1）。最新输出接收核分布在 28–55（28:9 29:7 30:10 31:12 32:3 33:7 34:6 35:5 36:4 37:6 38:3 39:8 40:5 41:1 42:8 43:4 44:4 45:4 46:7 47:5 48:9 49:5 50:3 51:2 52:8 53:2 54:8 55:5）。
- BS512（n=160）：由 stripe（0:37 7:25 1:18 3:15 6:13 4:12 5:7 2:1）与 expand（23:19 22:4 19:3 20:2 17:1 16:1 21:1 18:1）收尾，无 receive 收尾；最新输出接收核均匀分布在 28–55（min 1 max 13）。

`inline_prefix_rows` / `prefix_fanout_rows` / 展开行：
- BS1 `inline_prefix_rows`：160/160 卡轮恒为 8（分布 `{8:160}`，共 1280 行），落在 28–35 号接收核（每核每轮 1 行）；160/160 最晚输出接收核命中 inline prefix。`prefix_fanout_rows` BS1 全 0。
- BS32 `prefix_fanout_rows`：160/160 卡轮非零，均值 8.6125（min 2 max 14；分布 2:1 4:14 6:29 8:39 10:50 12:22 14:5），`prefix_fanout_lanes` 均值 4.3063（1:1 2:14 3:29 4:39 5:50 6:22 7:5），合计 689/1280 提前 lane（R56 704/1280），全部位于 8–15 核且每次提前 2 行、每提前事件 2 行；`prefix_fanout_first/last` 24.5811/29.4721 µs（R56 24.5359/29.5669）。BS1/BS512 `prefix_fanout_rows` 均 0。
- 重复目的卡展开行数（每卡轮 sum）：BS1 `expanded_rows` 均值 8.0000（min 5 max 11；stripe 630 / expand 650 / receive 0），`mirror_rows` 均值 0；BS32 expanded 均值 256（min 228 max 284；stripe 20500 / expand 20460 / receive 0），mirror 均值 0；BS512 expanded 均值 4096（min 3968 max 4240；stripe 327550 / expand 327810 / receive 0），mirror 均值 1024。

## Combine 分项

配对供数（每轮 rank 与 rank^16 配对，全卡均值，µs；R57 / R56（Δ））：

| BS | 首笔 | 25% 行 | 50% 行 | 75% 行 | 末笔 | 对端末次观测 | 对端最后输出 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 18.0904 / 18.6576（−0.57） | 18.0904 / 18.6576 | 18.0904 / 18.6576 | 18.0904 / 18.6576 | 18.0904 / 18.6576（−0.57） | 31.5379 / 32.1851（−0.65） | 32.6740 / 33.3548（−0.68） |
| 32 | 19.3684 / 18.86（+0.51） | 21.6589 / 21.19（+0.47） | 22.6366 / 22.08（+0.56） | 23.4595 / 22.87（+0.59） | 25.7883 / 24.60（+1.19） | 42.5536 / 42.12（+0.43） | 43.5579 / 43.02（+0.54） |
| 512 | 30.1469 / 30.06（+0.09） | 64.2873 / 68.89（−4.60） | 90.7563 / 95.19（−4.43） | 111.3810 / 117.84（−6.46） | 136.9749 / 145.75（−8.78） | 196.2968 / 193.61（+2.69） | 197.6169 / 194.66（+2.96） |

- payload 25/50/75% 提交（µs）：BS1 18.0904/18.0904/18.0904（单笔）；BS32 21.7154/22.6587/23.4733；BS512 64.2873/90.7563/111.3810（与 rows 同点，因该档按整行顺序提交）。`max_card_post_gap_us`：BS1 0，BS32 2.1199，BS512 4.0130。
- 每 return row 成本（µs/row，总 prep/总提交/总 codec stall 分别除以总行数）：BS1 prep 1.0105 / issue 3.4038 / codec 0；BS32 prep 1.279218 / issue 2.401326 / codec 0.451726；BS512 prep 2.378101 / issue 1.086374 / codec 0.837416（按 member row 口径：BS1 0.1263/0.4255/0，BS32 0.1597/0.2999/0.0564，BS512 0.2968/0.1356/0.1045）。三档 `clipped_runs=0`。
- 供数模型：`model_idle_us` BS1 0、BS32 1.1888、BS512 12.0261（R56 0 / 1.2142 / 13.4034）；`model_idle_to_rows25_us` BS32 1.1399、BS512 12.0261，`model_idle_after_rows25_us` BS32 0.0490、BS512 0；模型不含报文开销/相邻卡竞争/真实 SQ 深度，不能单独证明 NIC 断流。
- 最差卡次：最差供数（按 idle/gap）：BS1 rank0 iter5 idle 0、maxgap 0（无缺口）；BS32 by_idle rank26 iter5 first/last_post 16.138/27.809、maxgap 2.864、model_idle 5.3283，by_gap rank16 iter6 maxgap 5.445、idle 5.0968；BS512 rank31 iter7 first/last_post 17.734/138.768、maxgap 12.158、model_idle 25.2837。最差 Combine end：BS1 rank2 iter9 end 35.801（last_return 18.714、last_observed 34.275、return_wqes 1、return_qps 1；R56 最差 rank2 iter7 end 36.468）；BS32 rank29 iter9 end 45.401（last_return 28.85、last_observed 44.256、wqes 32、qps 32；R56 rank13 iter8 end 46.293）；BS512 rank16 iter5 end 216.888（last_return 135.976、last_observed 211.328、wqes 512、qps 32；R56 rank26 iter7 end 207.273）。
- BS512 最忙核均值（R57 / R56）：end 200.9455 / 197.0163，push_end 154.5661 / 149.5662，final_last_token 196.9654 / 194.1998，output_done 197.4641 / 194.4820。有效带宽估算（发送端首笔到配对卡末次接收）：return_bytes 3,140,736 / interval 165.6411 µs = 19.0 GB/s per card、606.8 GB/s / 32 cards（R56 19.3 / 616.0）；为返回 payload/窗口估计，不是网卡线速测量。

短任务与回传统计（每卡轮均值，n=160 除非标注；空字段不记 0）：
- BS1：`short_polls 6.4813`（R56 5.3563，+1.1250）、`short_inputs 11.4750`（R56 11.3375）、`short_forwarded 0.0312`（总计 5，5/160 卡轮为 1）、`short_prefetches 3.7313`（R56 0）、`short_first_probe_us 6.4040`（R56 5.9707，+0.4333）、`short_owner_ready_us 14.0598`（R56 14.2271，−0.1673）、`short_half_ready_us 13.9705`（R56 14.1048，−0.1343，n=155）。**BS1 `short_half_ready_us` 缺失 5/160 卡轮，位于 rank 6 的 iter 5–9，为未记录（不是 0），这 5 轮 `short_forwarded=0`。**
- BS32：`short_polls 352.9125`（R56 276.2063，+76.7063）、`short_inputs 651.2250`（R56 538.7750，+112.4500）、`short_forwarded 2.4062`（R56 0，总计 385，155/160 卡轮非零）、`short_prefetches 89.4375`（R56 0）、`short_first_probe_us 6.3605`（R56 5.9012，+0.4592）、`short_owner_ready_us 14.2945`（R56 14.0459，+0.2486）、`short_half_ready_us 16.7791`（R56 16.0619，+0.7173，n=160）。
- BS512：`short_polls/short_inputs/short_forwarded/short_prefetches` 均为 0，`short_first_probe_us/short_owner_ready_us/short_half_ready_us` 全为空（BS512 不启用短任务路径；空字段未记录，不当作 0 耗时）。

BS32 最晚回传发送核（以快路径 `short_owner_ready` 最大定位，R57 / R56（Δ））：`short_owner_ready 22.6274 / 21.3974（+1.2300）`、`short_half_ready 22.3937 / 21.0973（+1.2964）`、`short_first_probe 7.0282 / 6.6574（+0.3708）`、`partial_begin 4.6646 / 4.9388（−0.2742）`、`partial_end 26.1075 / 24.9832（+1.1243）`、`first_wqe 25.6457 / 24.3486（+1.2971）`、`last_wqe 25.6729 / 24.3571（+1.3158）`、`partial_send_first 25.8039 / 24.4892（+1.3147）`、`partial_send_last 25.8131 / 24.5008（+1.3123）`、`subtotal_post0 25.8326 / 24.6037（+1.2289）`。半区与最后一次准备/下发整体后移约 1.2–1.3 µs，未观察到等待减少。

回传/配对不变量（逐卡轮验证 160/160）：
- `return_wqes = single_posts = owner_rows`；`pair_posts=0`、`solo_rows=0`；三档 tail 表 `explicit_roce_quiets=0`。
- `return_qps`：BS1 恒 1（每卡轮 return_wqes=1）；BS32 等于 return_wqes（31/32）；BS512 恒 32，return_wqes 为 508/510/511/512，每个 QP 最多 16 行（由 `roce_posts.csv` 逐行核对）。
- `roce_posts.csv` 共 87065 行（BS1 160、BS32 5115、BS512 81790），每行 `rows=1`，每卡轮条数等于 `return_wqes`；每个 QP 首末笔与总数一致。
- 成员/半区/回传实际字节：return_bytes=combined_payload_bytes BS1 8704、BS32 202576、BS512 3140736（每卡轮）；member_rows BS1 8、BS32 256、BS512 4096；BS512 半区单行 `half_single=268.5312`、BS1 0.9375、BS32 16.75（每卡轮均值，含填充与轮次）。
- raw/packed 口径：BS1 `raw_members=1280`、`raw_returns=160`、`packed_members=0`、`packed_returns=0`；BS32 `raw_members=40960`、`raw_returns=385`（与 `short_forwarded` 逐卡轮相等）、`packed_members=0`、`packed_returns=4730`；BS512 `raw_members=0`、`raw_returns=0`、`packed_members=655360`、`packed_returns=81790`。`short_forwarded` BS1 总 5、BS32 总 385，且逐卡轮 `<= single_posts` 与 `<= member_rows`，计入 single_posts、不计入 solo_rows。

## 通信前提、验证范围与回传

- 保留 HNS 1825、SHMEM NBI PUT、双 bank、固定 normal 路由、同流同序回放与既有全卡输出验收；三档固定输入每对同号卡双向贡献，跨轮推进依赖对端消费，未在未完成时释放源区；本次不覆盖任意单向流量、跨轮路由突变、异步多流或异常退出。
- 三档精度 3/3 passed（Dispatch 四来源/路由/FP32 权重/量化/零系数，Combine 真实 handle 输入），`combine_input=dispatch`，`operator_status=ok`、`errors` 空，无 dispatch/combine failure 快照。
- 证据核对：192 份 stages JSON、384 份 cache JSON、384 份 clock JSON、384 份 replay JSON；cache/clock/replay 校验 384/384 通过；每份 replay `count_outputs_checked=10`（dispatch 10 + combine 10），共 960 次输出核对（四来源 fold）；32 份 `loaded_rank_*.json` 均记录从独立临时包目录导入，SPOT_CACHE_LIB sha 唯一，节点 wheel SHA 与生成包一致，9 份 JIT/启动头文件 32 卡一致并与 result comparison 一致；`checks_r57.txt` 165 OK / 0 FAIL；`admission.csv` 列出六项 admission 与 input_source（仅 BS512 D/C pass，其余四项 fail 原因均为 clean 均值未严格低于目标）。
- 回传内容：`cases.json`、`summary.json`、`summary.csv`、`ranks.csv`、`r57_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`（每档逐核 32×5×56 行）、`case_*/normal/`（32×progress_rank、dispatch_result、combine_result、result）、32×`loaded_rank_*.json`、`evidence_ranks.tar.gz`（384 cache/clock/replay + 192 stages 原始 JSON）、`logs/`（两机 run/build/wheel/shmem 日志 `.log.gz`、构建/运行脚本、lock_holder、exits）、`analysis_r57.txt`、`checks_r57.txt`、`environment.json`、`admission.csv`、`SHA256SUMS`。
- 失败/回退处理：无运行失败；整体为 partial（性能 2/6）。无需诊断重放，无失败快照；没有删除或修改原始证据。

## 结论与建议

R57 完整跑通（3/3 精度，2/6 性能目标）：BS512 维持 Dispatch/Combine 双达标但 Combine 余量仅 1.48 µs，供数提前被末尾 gather/等待抵消；BS32 Dispatch stages 明显改善（`direct_fanout_end`/`rx_last_output` 提前约 1.4/2.9 µs）但 clean 仅小幅改善仍 FAIL，Combine 因最晚发包核依赖就绪 +1.2–1.3 µs 而小幅退化；BS1 受 `mirror_end` 后移（+2.13 µs）与 Combine 短路径开销影响，D/C 分别 +0.80/+0.44 µs 且均未达目标。建议后续围绕 BS32 Combine 最晚发包核依赖链与 BS512 尾部 gather/等待定位，同时复测 BS1 `mirror_end`/BS32 `mirror_end` 后移对 clean 的影响。
