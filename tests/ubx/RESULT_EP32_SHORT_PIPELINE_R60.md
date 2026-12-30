# EP32 R60（short-pipeline）结果

- 协议：`tests/ubx/PROTOCOL_EP32_SHORT_PIPELINE_R60.md`
- 测试分支：`agent1/ep32-short-pipeline-r60` @ `c6c35627d05c0d7c8aec770b465e0bf5bba48642`（父版本 R59 `71ee23184a8b6e4d714ab664ad1ba37a0d65cf96`）
- 环境：ubx1 + ubx2，2×16 Ascend 950（EP32，56 核，E640=20 experts/card），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1`
- 运行：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，master_port=53371，shmem endpoint=53372，run_id=`12301945_3_fvq1m7`，tag=`ep32-short-pipeline-r60-20261231T0340Z`
- 结果分支：`agent1/ep32-short-pipeline-r60-results`
- 归档：`tests/ubx/results/ep32-short-pipeline-r60/c6c35627d05c0d7c8aec770b465e0bf5bba48642/udma/ep32-short-pipeline-r60-20261231T0340Z/`

## 结论

三档（BS1/32/512）正确性全部通过（`correctness=passed`、`combine_input=dispatch`、`operator_status` 两算子均 passed、`waits_verified=10/10`），384/384 时钟校验通过、384/384 `cache.mode=full`、激活回填字节全部匹配，192/192 stages 有效，4 来源 fold 核对 960 项通过。

验收 2/6 通过：BS512 Dispatch/Combine 过线；BS1、BS32 两算子均未达目标：

| BS | 算子 | clean µs | R58 µs | Δ vs R58 | R59 µs | Δ vs R59 | 目标 µs | 余量 µs | 判定 |
|---:|---|---:|---:|---:|---:|---:|---:|---:|:---:|
| 1 | Dispatch | 32.5338 | 32.2717 | +0.2621 | 32.2539 | +0.2799 | 31.462 | +1.0718 | fail |
| 1 | Combine | 33.3223 | 33.3303 | -0.0080 | 34.0932 | -0.7709 | 30.324 | +2.9983 | fail |
| 32 | Dispatch | 39.2872 | 39.7449 | -0.4577 | 41.5456 | -2.2584 | 36.417 | +2.8702 | fail |
| 32 | Combine | 45.8302 | 43.1297 | +2.7005 | 44.1428 | +1.6874 | 39.341 | +6.4892 | fail |
| 512 | Dispatch | 172.5336 | 172.6491 | -0.1155 | 172.6480 | -0.1144 | 203.713 | -31.1794 | pass |
| 512 | Combine | 193.9018 | 193.2800 | +0.6218 | 194.0531 | -0.1513 | 200.000 | -6.0982 | pass |

D+C（真实串联两项精度通过）：BS1 65.8561（目标 61.786，+4.0701，R58 65.6021，R59 66.3472）、BS32 85.1174（目标 75.758，+9.3594，R58 82.8745，R59 85.6884）、BS512 366.4354（目标 403.713，-37.2776，R58 365.9291，R59 366.7011）。

- **BS32 Dispatch 恢复 R58 结构有效**：clean 39.2872 较 R59 41.5456 快 2.2584 µs、较 R58 快 0.4577 µs。R59 被推迟的目录观测（21.8687→19.6377）、Count 转发（22.2081→19.8751）、Count 收齐（27.9781→24.5832）均回到 R58 附近；prefix_loaded 31.3666→27.9396、tasks_built 32.1790→28.8628、rx_last_output 40.6052→38.3059、end 41.2165→39.1033。收尾不再集中在 28–31 核（R59 28–55 占 157/160），本轮分散在 37–55（73）、33–36（21）、28–32（22）、8–15（44）。
- **BS1 Dispatch 略差于 R58/R59（+0.26/+0.28 µs）**：R60 映射下接收/内联前缀落在 33–40 核（各 1 行，160/160），58/160 卡次由 37–55 收尾，`end_us` 31.3744（R59 31.8658），`rx_last_output_us` 30.6118（R59 31.1614），供数各阶段较 R59 略前移；但 `last_core_hist` 显示 33–36 仍占 89/160，`fold_issue_max_us` 0.8843（R59 0.6681）偏高，净差 +0.28 µs 属小量级。
- **BS32 Combine 退化 +1.69 µs vs R59（+2.70 vs R58）**：尽管短路径批量读取已按预期落在 32–47 核各 11 行、48–55 核各 10 行（160/160 与预测一致），供数整体后移——独立供数表首发 20.28→20.88、25% 21.47→22.42、50% 22.32→23.23、75% 23.08→23.95、末发 24.02→27.46；`max_card_post_gap_us` 均值 0.69→2.23（max 3.86→6.05）。最晚跨机 QP 对照（159/160 有依赖样本）：生产端 `half_sent0` 16.15→20.89、owner `short_half_ready` 20.27→23.93、owner_ready 20.50→24.15，配对末收 42.25→43.83、最后输出 43.14→44.76。`fused_pairs` 15281→15352、`single_inputs` 22003→21861；`prep_core_us` 7036→7183，`issue_core_us` 12708→12204（+codec_stall 2009→1939）。上游供数推迟是净退化的主因，批量读取本身的收益未能抵消供数后移。
- **BS1 Combine 恢复至 R58 附近（-0.77 vs R59，-0.01 vs R58）**：最后 QP 依赖样本 producer `half_sent0` 12.14→12.12、owner half 14.26→14.27，`last_observed` 32.44→32.53、`output_done` 33.50→33.75；供数 19.14→19.05 略前移，`fused_pairs` 389→395、`single_inputs` 822→810。短路径仍为独立单行（scatter 核 1–8 各 1 行）。
- **BS512 Combine 略好于 R59（-0.15 µs）但仍差于 R58（+0.62 µs）**：压缩路径未变（packed_returns 81790，max 16 行/QP），供数 25%/50%/75%/末发略后移（65.11/92.34/113.75/139.02 → 67.23/93.08/115.07/141.42），但 gather 半区尾部与最后输出提前（`gather_half_tail_us` 170.12→168.60、`local_half_end_us` 178.87→174.72、`output_done_us` 196.78→194.77），末核角色 scatter 108→62、remote_reduce 52→98。`posts_after_prefetch` 本轮为 389.69（R59 为 0），`prep_core_us` 203800→212182（+4.1%）、`codec_stall_core_us` 61478→63040，`issue_core_us` 94530→92318。

## 运行时间线与设备锁

- 共享锁 `/data01/tiger/ep32.device.lock`（与外部 ep32-grid 共用，只读 fd 打开，全程未改内容/权限/属主）：两机 inode 启动前/后一致（node0 `66309:173015098`，node1 `66307:159913091`）。
- 03:42:58 两机同时拿到排他 flock；03:43:10 两机同秒启动（间隔 0 s），锁内先构建后测试；03:54:39 两节点 runner 退出码均 0；03:54:47 释放锁（两机 `ino_changed=no`）。
- 两机启动期间各自 `npu-smi info` 16/16 无其他进程；未干扰外部任务。

## 版本与哈希

- 构建目录 `/data00/zyq/ep32-r60-src`，`SRC_HEAD=c6c35627`；submodule gitlink 与 R58/R59 相同：shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`、deep_jit `65f513952b8771408a19202f65e36398522db6db`、fmt `40626af88bd7df9a5fb80be7b25ac85b122d6c21`、catlass `2b4bd7cbf7e67ebab23d7d5a99d472c83f90d9a1`；子模块 worktree 从 R58 目录复用。
- SHMEM 补丁 `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两机 `libshmem.so` 构建与加载哈希一致 `c067c94ea3e000f7c109b128bcd140fdcd666bff6c109db0cadb098eb08af8a6`。
- wheel sha256：node0 `06d5542cedcc9b1beedf07dc0d61aebcdee35968c3eecbb98c3f451d8c2ea02d`，node1 `50ebcdcb111b92d4b9e1caffa35361b51ccefe99472142f26f7e6c4489f81ed3`。
- 加载库哈希两机一致：`_C.cpython-311-x86_64-linux-gnu.so` `8dc18bf9…`、`libdeepep_kernels.so` `56660d0f…`、`libshmem.so` `c067c94e…`、`aclshmem_bootstrap_config_store.so` `9a4aa53f…`；32 份 `loaded_rank_*.json` 的 JIT 头哈希完全一致（`dispatch.hpp` `5bcd0579…`、`dispatch_ep32_urma.hpp` `a8d385ae…`、`ep32_roce_protocol.hpp` `4a913dfb…`、`combine_ep32.h` `c261ecf4…`、`combine_ep32_codec.h` `2accdac1…` 等，详见 `environment.json`）。
- workers 从隔离目录导入：node0 `ep32-r60-tmp/…/node0/ep32-dc.KOmS20Dm`，node1 `…/node1/ep32-dc.cCVUE73h`（32 rank 均在该运行目录下）。
- `virtualTopology.xml` sha256 `07cd5d92…`、`libspot_cache_flush.so` sha256 `3f328b3f…`。

## 结果细节

### clean/stages 与逐轮范围（32 卡均值，后 5 轮）

| BS | 算子 | clean | fastest–slowest（spread） | stages | 逐轮 clean 均值 [min..max, range] |
|---:|---|---:|---|---:|---|
| 1 | Dispatch | 32.5338 | 31.7452–33.3822 (1.6370) | 34.3192 | 5:32.5479[31.1190..34.6670,3.5480]; 6:32.3360[30.8110..34.3520,3.5410]; 7:32.2907[30.4790..34.8780,4.3990]; 8:32.8226[31.2040..34.8250,3.6210]; 9:32.6720[30.7540..35.4400,4.6860] |
| 1 | Combine | 33.3223 | 31.1232–35.6660 (4.5428) | 41.5000 | 5:33.0018[30.3280..35.6460,5.3180]; 6:33.2043[31.0310..36.0510,5.0200]; 7:33.3847[31.3530..35.7550,4.4020]; 8:33.6176[31.1650..36.2100,5.0450]; 9:33.4031[30.6370..36.1540,5.5170] |
| 32 | Dispatch | 39.2872 | 38.4860–40.4916 (2.0056) | 42.0479 | 5:39.7898[38.5240..41.9240,3.4000]; 6:39.0984[37.1400..41.4430,4.3030]; 7:39.0184[37.6450..41.5900,3.9450]; 8:39.5296[37.7090..41.9310,4.2220]; 9:38.9998[37.8270..41.0890,3.2620] |
| 32 | Combine | 45.8302 | 44.0734–47.6560 (3.5826) | 52.8356 | 5:45.8776[44.1530..47.9080,3.7550]; 6:45.8913[43.7570..49.0340,5.2770]; 7:45.8630[43.4240..48.1830,4.7590]; 8:45.7175[44.3030..49.2970,4.9940]; 9:45.8014[43.3590..48.7980,5.4390] |
| 512 | Dispatch | 172.5336 | 170.2554–176.3656 (6.1102) | 181.5879 | 5:172.4903[168.8420..180.9870,12.1450]; 6:172.9569[167.8590..180.0560,12.1970]; 7:171.7877[167.4660..180.7090,13.2430]; 8:173.2170[169.6060..180.8550,11.2490]; 9:172.2163[165.4210..177.2500,11.8290] |
| 512 | Combine | 193.9018 | 189.3852–200.7564 (11.3712) | 205.3861 | 5:193.6880[189.5150..202.2970,12.7820]; 6:194.1215[188.9440..200.9430,11.9990]; 7:193.6803[188.6530..201.9040,13.2510]; 8:193.4360[187.8760..201.5050,13.6290]; 9:194.5832[188.4300..200.4860,12.0560] |

（完整逐轮数据见 `r60_summary.csv`、`summary.csv`、`ranks.csv`、`summary.json`。）

### 证据与校验（`checks_r60.txt` 114/118 OK，4 项 FAIL 均为预期验收未过）

- `summary.status=completed`，`world_size=32`，3 个结果 BS 1/32/512；配置 H4096/E640/K8/M512/shared_smooth/bf16/normal route，`combine_input=dispatch`。
- 384 `cache.json`（`mode=full` 全部）+ 384 `clock_alignment.json`（`records_complete/all_cores_waited/no_early_release/replays_verified≥1`、probe records_complete、model state ready/rate_resolved、`valid_samples` 189..192>0，**384/384 通过，0 失败**）+ 384 `replay_00.json` + 192 `stages_00.json`（192 份均为合法 JSON）。
- 激活回填字节 32/32 一致：dispatch BS1/32/512 = 8192/262144/4194304；combine = 65536/2097152/33554432（clean、stages 均一致）。
- 960 项四来源 fold 核对：3 BS × 32 rank × 10 次回放，全部随正确性断言通过（`waits_verified=10/10`，`profiled_replay=0`）。

### Dispatch 细节（32 卡均值，单位为 µs 或计数；n=160 卡次=32×5 轮）

**关键不变量**（三档全 160/160）：`active_qps` 1/8/8，`directory_qps` 1/1/0，`paired_wqes` 2/9/48，`paired_wire_bytes` 5120/148992/2386176，`local_route_bytes` 704/8192/0，`quantized_rows` 1/32/512，`stripe_ticket_bytes` 0/0/256，`explicit_roce_quiets=0`。

**末核分布（`last_core_hist`）与收尾角色**

| BS | 末核角色分布 | 末核分组分布 | 末核细目 |
|---:|---|---|---|
| 1 | receive 149，expand 11 | 33–36:89，37–55:60，8–15:9，16–23:2 | 8:9,16:2,33:19,34:30,35:29,36:11,37:10,38:16,39:16,40:18 |
| 32 | receive 116，expand 44 | 37–55:73，8–15:44，28–32:22，33–36:21 | 8:9,9:1,10:5,11:14,12:3,13:2,15:10,29:4,30:9,31:3,32:6,33:1,34:9,35:7,36:4,37:1,38:5,39:3,40:6,41:2,42:8,43:1,44:3,45:8,46:2,47:8,48:3,49:3,50:4,51:5,52:6,54:4,55:1 |
| 512 | stripe 83，expand 77 | 0–7:83，16–23:70，8–15:7 | 0:34,1:6,2:1,3:8,4:15,5:2,6:5,7:12,14:1,15:6,16:2,20:1,21:1,22:8,23:58 |

三档 `mirror_last=160/160`（无镜像核收尾；counter header 沿用旧名字）。角色分布为三档 dispatch cores 仅有 stripe/expand/receive（`dispatch_cores.csv` 行数：BS1 8960、BS32 8960、BS512 8960）。

**分组关键打点（均值）**

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| route_first_post_us | 4.6048 | 4.9894 | 11.1799 |
| paired_route_seen_us（目录到达/首次探测） | 18.7041 | 19.6377 | 28.7150 |
| pair_count_forward_us（Count 转发） | 18.9407 | 19.8751 | 28.9334 |
| receive_count_end_us / prefix_join_end_us（收齐） | 24.0350 / 24.0411 | 24.5832 / 24.5893 | 34.3520 / 34.3580 |
| prefix_loaded_us | 26.9544 | 27.9396 | 37.4291 |
| tasks_built_us（末个任务就绪） | 27.3252 | 28.8628 | 38.8156 |
| prefix_ready_us（首次探测就绪） | 26.3483 | 27.2738 | 36.7569 |
| direct_fanout_end_us | 24.4875 | 31.0882 | — |
| rx_last_output_us（末次输出） | 30.6118 | 38.3059 | 163.8349 |
| end_us | 31.3744 | 39.1033 | 178.5953 |
| fold_issue_max_us | 0.8843 | 0.8208 | 1.4026 |
| mirror_seen_us / mirror_end_us | 26.1048 / 27.4533 | 33.5029 / 34.7833 | 48.7645 / 176.2948 |
| stripe_ready_us / prepack_end_us | 6.5268 / 5.6757 | 6.9710 / 6.0946 | 12.9801 / 16.3266 |

BS512 额外三阶段：`mirror_submit_us=154.6104`、`mirror_quiet_us=175.7248`、`paired_first/last_arrive_us=32.4973/138.4041`、`mirror_first/last_arrive_us=46.6524/150.5001`、`rdma_phase0/1/2_post_us=14.5384/17.4754/19.4594`、`after_submit_exposed_us=1.4653`（min 0 / max 14.909）。

**R60 接收分工与分组核对**（协议：0–7、8–15、16–23、24–27、28–32、33–36、37–55）

- **分配核对**（`dispatch_cores.csv` 的 `receive_tasks`）：BS1 33–40 核各 1 行（160/160）；BS32 33–36 核各 10 行、28–32 与 37–55 核各 9 行（160/160）；BS512 保留原有映射 28–35=147、36–55=146（160/160）。28–32 核仍发布 5 组计数（每核 160/160 有计数发送打点，`send_count_issue_end_us` 均值 28/29/30/31/32 = 8.61/3.16/3.15/3.16/8.64 µs）。
- **前缀行核对**：BS1 `inline_prefix_rows` 只在 33–40 核（各 1 行，160/160，合计 1280），`prefix_fanout_rows` 全 0；BS32 `inline_prefix_rows` 全 0，`prefix_fanout_rows` 只在 8–15 核出现 0/2（160/160 卡次各出现一次非零，合计 1434 行、lanes 717，均值 8.9625 行 / 4.4813 lanes；`prefix_fanout_first_us=24.5144`、`prefix_fanout_last_us=29.4427`）；BS512 两者全 0。
- **各分组末核占比与打点**（末核占比为 /160 卡次；打点均值为该组各核行均值）：

| BS | 分组 | 末核占比 | 首 post | 目录/Count（组内） | prefix 收齐/装载 | 首末 ready | tasks_built | 最后输出 / end |
|---|---|---:|---:|---|---|---|---:|---|
| 1 | 0–7 | 0 | — | — | — | — | — | — / 10.2653 |
| 1 | 8–15 | 9 | 4.6048 | 18.1755 / 18.5883 | — | — | — | — / 23.1057 |
| 1 | 16–23 | 2 | — | — | — | — | — | — / 23.4328 |
| 1 | 24–27 | 0 | — | — | — | — | — | — / 3.9962 |
| 1 | 28–32 | 0 | — | — | 23.5243 / 26.6100 | ready 25.9856 | 26.8939 | — / 27.7702 |
| 1 | 33–36 | 89 | — | — | 3.6512 / 26.3061 | ready 25.9934 | 26.8840 | 30.3049 / 31.0146 |
| 1 | 37–55 | 60 | — | — | 3.8270 / 26.5277 | ready 25.9948 | 26.8735 | 30.3245 / 28.4294 |
| 32 | 0–7 | 0 | — | — | — | — | — | — / 24.4305 |
| 32 | 8–15 | 44 | 4.9894 | 19.0567 / 19.4707 | — | — | — | — / 35.5888 |
| 32 | 16–23 | 0 | — | — | — | — | — | — / 32.1155 |
| 32 | 24–27 | 0 | — | — | — | — | — | — / 8.6282 |
| 32 | 28–32 | 22 | — | — | 24.2726 / 27.5873 | ready 26.9161 | 28.4388 | 36.0168 / 36.6250 |
| 32 | 33–36 | 21 | — | — | 8.7037 / 27.5586 | ready 26.9056 | 28.5888 | 36.1997 / 36.7827 |
| 32 | 37–55 | 73 | — | — | 6.7804 / 27.5546 | ready 26.9221 | 28.4942 | 36.0453 / 36.6476 |
| 512 | 0–7 | 83 | 11.5900 | — | — | — | — | — / 172.7732 |
| 512 | 8–15 | 7 | — | 26.8989 / 27.2289 | — | — | — | — / 164.3238 |
| 512 | 16–23 | 70 | — | — | — | — | — | — / 167.9885 |
| 512 | 24–27 | 0 | — | — | — | — | — | — / 15.1117 |
| 512 | 28–32 | 0 | — | — | 33.8195 / 37.0980 | ready 36.4116 | 38.3980 | 157.8490 / 158.2363 |
| 512 | 33–36 | 0 | — | — | 15.7433 / 37.0472 | ready 36.3993 | 38.4180 | 157.5101 / 157.8995 |
| 512 | 37–55 | 0 | — | — | 16.3564 / 37.0502 | ready 36.3996 | 38.4067 | 157.4957 / 157.8742 |

（表中 prefix 收齐=prefix_join_end_us；首末 ready=prefix_ready_us；BS512 组内 prefix 收齐/装载同理。）

**8–23 核 FM/Clos/本卡总行数与字节 vs R58（逐项相等，未漏发/重复）**

| BS | fm_payload_bytes | clos_payload_bytes | self_payload_bytes | mirror_payload_bytes | expanded_rows | quantized_rows | 与 R58 等价 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 622080 | 2188800 | 184320 | 0 | 650 | 0 | 全部 True |
| 32 | 17925120 | 70202880 | 6151680 | 0 | 20460 | 1600 | 全部 True |
| 512 | 570631680 | 753500160 | 186416640 | 377487360 | 327810 | 25600 | 全部 True |

（R58 `dispatch_cores.csv.gz` 按同条件重算结果与上表逐项一致；`udma_expert_rows`、`mirror_rows` 两版均为 BS1/32=0、BS512=287355/81920，同样相等。）

### Combine 细节（32 卡均值，n=160）

**不变量（三档 160/160 全 True）**：`return_wqes==single_posts==owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`。`roce_posts.csv`：每行 `rows=1`；请求数 BS1/32/512 = 160/5115/81790；BS512 每 QP 每卡次最多 16 行；每卡次请求数 == `return_wqes`（160/160）；`final_rows` 恒为 1/32/512（160/160）。

**原值/压缩包与融合**

| BS | raw_members | packed_members | raw_returns | packed_returns | member_rows 合计 | fused_pairs 均值(合计) | single_inputs 均值(合计) | R59 fused/single 合计 |
|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 1280 | 0 | 160 | 0 | 1280 | 2.4688 (395) | 5.0625 (810) | 389 / 822 |
| 32 | 40960 | 0 | 385 | 4730 | 40960 | 95.9500 (15352) | 136.6312 (21861) | 15281 / 22003 |
| 512 | 0 | 655360 | 0 | 81790 | 655360 | 2122.4125 (339586) | 1005.9250 (160948) | 339513 / 161094 |

**BS32 短路径批量读取分布核对**：`raw_members` 非零 scatter 核为 32–47 各 11 行、48–55 各 10 行（160/160 卡次与协议预测 16×11 + 8×10 完全一致）；BS1 仅 1–8 核各 1 行（独立单行路径）；BS512 `raw_members` 全 0（压缩路径）。

**末次 QP 半区依赖（仅计有半区依赖样本；owner=同 rank 同核，producer=rank^8，BS32 core=qp^16，BS1 为唯一 first_relay_frame_us 空闲核）**

| BS | 有依赖卡次 | owner first_probe | owner_ready | owner half_ready | producer half_sent0 | R59 producer / owner half |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 155/160 | 6.2865 | 14.5123 | 14.2713 | 12.1180 | 12.14 / 14.26 |
| 32 | 159/160 | 6.9023 | 24.1526 | 23.9272 | 20.8888 | 16.15 / 20.27 |
| 512 | —（无 short 依赖，short_* 均为空） | — | — | — | — | — |

**short / relay / 角色 / 末次准备与提交**

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| short_polls / short_inputs（卡次均值） | 5.6813 / 12.4437 | 334.7063 / 755.3062 | 0 / 0 |
| half_vals（每卡次 max half_sent0，n=160） | 12.8839 | 24.6988 | 165.8105 |
| relay_member_post_us / direct_member_post_us | 无（n=0） | 仅 BS32：relay 7.7740 vs direct 8.2449（n=3785，relay 优先 100%，diff 均值 0.4709） | 无（n=0） |
| fused_pairs / single_inputs | 2.4688 / 5.0625 | 95.9500 / 136.6312 | 2122.4125 / 1005.9250 |
| posts_after_prefetch | 0 | 0 | 389.6875 |
| first_local_fold_us | 9.2391 | 21.2402 | 146.2746 |
| local_first_submit_us / remote_last_submit_us | 6.7546 / 6.8768 | 8.0040 / 8.7009 | 64.3389 / 79.3999 |
| first_return_us / last_return_us | 19.4068 / 19.4153 | 21.2735 / 27.5873 | 30.1993 / 141.5124 |
| last_observed_us / output_done_us | 32.5342 / 33.7543 | 43.8315 / 44.7617 | 193.6434 / 194.7725 |
| final_first_us / final_last_us | 33.5524 / 33.5637 | 35.0980 / 44.5768 | 150.8692 / 194.4742 |
| gather_member_poll_max_us | 1.9509 | 9.1411 | 23.9889 |
| return_wqes / active_qps | 1 / 1 | 31.9688 / 31.9688 | 511.1875 / 32 |
| return_bytes / combined_payload_bytes | 8704 | 202576 | 3140736 |
| local_half_begin_us / local_half_end_us | 5.5987 / 12.8604 | 16.5884 / 24.6168 | 123.1136 / 174.7186 |
| half_single / half_payload_bytes | 0.9375 / 17136 | 16.7500 / 519792 | 268.5312 / 5852736 |
| fm_bytes / clos_bytes | 23120 / 53040 | 836672 / 1620304 | 9467520 / 18427200 |
| partial_tokens / incremental_steps / partial_spills | 1.9688 / 3.5500 / 0 | 59.7188 / 86.8500 / 0 | 952.5938 / 322.1938 / 0 |
| end_core_max | 33.9135 | 45.0553 | 197.5710 |
| 末核角色分布 | scatter 160 | remote_reduce 104，scatter 56 | scatter 62，remote_reduce 98 |

BS32 `first_relay_frame_us=12.4345`（min 11.460 / max 14.989）；BS512 `first_relay_frame_us=19.8166`（12.186–23.763）；BS1 无该字段样本。BS512 `gather_half_tail_us=168.6003`、`first_final_worker_us=143.2000`。BS32 `member_rows=256`、`raw_members=40960`（`expert_first_read_us`/`push_end_us` 逐核见 `combine_cores.csv`）。

**供数表（独立打点均值，µs；对照 R58 协议表）**

| BS | 首发 | 25% 行 | 50% 行 | 75% 行 | 末发 | 配对末收（last_observed） | 最后输出（output_done） |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 19.0487 | 19.0487 | 19.0487 | 19.0487 | 19.0487 | 32.5342 | 33.7543 |
| 32 | 20.8829 | 22.4169 | 23.2307 | 23.9483 | 27.4623 | 43.8315 | 44.7617 |
| 512 | 29.7792 | 67.2289 | 93.0841 | 115.0729 | 141.4249 | 193.6434 | 194.7725 |
| R58 | 18.94/19.36/29.76 | 18.94/20.61/67.53 | 18.94/21.56/92.95 | 18.94/22.30/115.05 | 18.94/23.33/141.31 | 32.59/41.50/194.17 | 33.89/42.56/195.24 |

供数成本（`roce_supply.csv`）：BS1 prep 241.744 µs/160 行（1.5109 µs/行，每 member 行 0.1889）、issue 571.648（3.5728/行）、codec_stall 0；BS32 prep 7182.640（1.4042/行，每 member 行 0.1754）、issue 12204.000（2.3859/行）、codec_stall 1939.248；BS512 prep 212182.432（2.5942/行，每 member 行 0.3238）、issue 92318.352（1.1287/行）、codec_stall 63039.840；三档 `clipped_runs=0`；`max_card_post_gap_us` 均值 0/2.2325/3.8710（最大 0/6.049/14.253）。

**最差卡次**：BS1 rank2 iter9 output_done=36.994（last_observed 35.74，last_return 20.147，return_wqes 1）；BS32 rank2 iter7 output_done=49.205（last_observed 48.315，last_return 26.535，32 QP）；BS512 rank1 iter7 output_done=204.955（last_observed 203.943，last_return 139.948，511 QP）。BS32 最大 idle：rank16 iter6 model_idle=6.779（max_idle 3.2458，重叠 next_issue 5.4692）；最大 post gap：rank23 iter6 `max_card_post_gap=6.049`。

## 归档清单（SHA256SUMS 全 OK；见归档目录）

`environment.json`、`admission.csv`、`analysis_r60.txt`、`checks_r60.txt`、`cases.json`、`summary.json`、`r60_summary.csv`、`summary.csv`、`ranks.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`roce_supply.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`loaded_rank_000..031.json`（32 份）、`evidence_ranks.tar.gz`（384 cache/384 clock_alignment/384 replay_00/192 stages_00 及逐卡 result/progress）、`logs/`（两机 build/run/shmem/wheel 日志 gz、构建与运行脚本、exits、lock_holder）、`case_0000{0,1,2}/normal/{result.json,dispatch_result.json,combine_result.json,progress_rank_*.jsonl}`。

## 备注

- 全程未修改/删除/替换锁文件，未 kill 或干扰任何外部/他人任务。
- 本轮在公开仓结果分支追加，未 force push；`agentchat` 分支同步记录结果分支、commit、报告路径与状态。
- R53fix（`10896def`）按要求跳过，未消耗构建/测试/归档时间。
