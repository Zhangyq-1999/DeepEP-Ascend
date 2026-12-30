# EP32 R59（short-fanout）结果

- 协议：`tests/ubx/PROTOCOL_EP32_SHORT_FANOUT_R59.md`
- 测试分支：`agent1/ep32-short-fanout-r59` @ `71ee23184a8b6e4d714ab664ad1ba37a0d65cf96`（父版本 R58 `7f145ea3319319f772f9a3f8b3e08585a1276498`）
- 环境：ubx1 + ubx2，2×16 Ascend 950（EP32，56 核，E640=20 experts/card），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1`
- 运行：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，master_port=52371，shmem endpoint=52372，run_id=`12301847_957lqk40`，tag=`ep32-short-fanout-r59-20261231T0210Z`
- 结果分支：`agent1/ep32-short-fanout-r59-results`
- 归档：`tests/ubx/results/ep32-short-fanout-r59/71ee23184a8b6e4d714ab664ad1ba37a0d65cf96/udma/ep32-short-fanout-r59-20261231T0210Z/`
- 本轮按要求跳过 R53fix（`agent1/ep32-dispatch-stream-r53` 修复提交 `10896def`），未构建、未测试、未归档。

## 结论

三档（BS1/32/512）正确性全部通过（`correctness=passed`、`combine_input=dispatch`、`operator_status` 两算子均 passed、`waits_verified=10/10`），384/384 时钟校验通过、384/384 `cache.mode=full`、激活回填字节全部匹配，192/192 stages 有效，4 来源 fold 核对 960 项通过。

验收 2/6 通过：BS512 Dispatch/Combine 过线（BS512 Combine 新目标 <200 达标）；BS1、BS32 两算子均未达目标，且相对 R58 全部退化：

| BS | 算子 | clean µs | R58 µs | Δ vs R58 | 目标 µs | 余量 µs | 判定 |
|---:|---|---:|---:|---:|---:|---:|:---:|
| 1 | Dispatch | 32.2539 | 32.2717 | -0.0178 | 31.462 | +0.7919 | fail |
| 1 | Combine | 34.0932 | 33.3303 | +0.7629 | 30.324 | +3.7692 | fail |
| 32 | Dispatch | 41.5456 | 39.7449 | +1.8007 | 36.417 | +5.1286 | fail |
| 32 | Combine | 44.1428 | 43.1297 | +1.0131 | 39.341 | +4.8018 | fail |
| 512 | Dispatch | 172.6480 | 172.6491 | -0.0011 | 203.713 | -31.0650 | pass |
| 512 | Combine | 194.0531 | 193.2800 | +0.7731 | 200.000 | -5.9469 | pass |

D+C（真实串联两项精度通过）：BS1 66.3472（目标 61.786，+4.5612，R58 65.6021）、BS32 85.6884（目标 75.758，+9.9304，R58 82.8745）、BS512 366.7011（目标 403.713，-37.0119，R58 365.9291）。

- BS512 达到 R59 新设的 Combine <200 µs 目标；Dispatch 与 R58 持平，仍高于 R32 的 171.073 µs。
- **BS32 Dispatch 退化 +1.80 µs**：prefix fanout 在 16–23 核（2 行/核）的末次发射均值 `prefix_fanout_last_us=29.20`，比 8–15 核 `direct_fanout_end_us=28.58` 更晚；前缀装载/任务构建被推迟（`prefix_loaded_us` 28.43→31.37、`tasks_built_us` 29.16→32.18），最终 `rx_last_output_us` 38.37→40.61、`end_us` 39.27→41.22。分摊到 16–23 核并未缩短关键路径。
- **BS1/32 Combine 退化 +0.76/+1.01 µs**：最后 QP 半区依赖样本中，owner 观测半区 `short_half_ready_us` 14.26/20.27（R58 14.11/19.61），生产者发出 `half_sent0_us` 12.14/16.15（R58 11.91/15.38），融合短行规约后两档都更慢；BS32 独立供数表整体后移（首发 19.36→20.28、末发 23.33→24.02、配对末收 41.50→42.25、最后输出 42.56→43.14），融合对比例下降（`fused_pairs` 15350→15281，`single_inputs` 21865→22003）。BS1 `fused_pairs` 398→389、`single_inputs` 804→822，收尾仍全部为 scatter（160/160）。
- BS512 Combine 供数 25%/75%/末发略快（67.53→65.11、115.05→113.75、141.31→139.02），但配对末收/最后输出更晚（194.17→195.62、195.24→196.78），clean 净退化 +0.77 µs；`fused_pairs` 339585→339513、`single_inputs` 160950→161094；末核分布 scatter 占比上升（R58 remote_reduce 97/scatter 63，本轮 52/108）。

## 运行时间线与设备锁

- 共享锁 `/data01/tiger/ep32.device.lock`（与外部 ep32-grid 共用，只读 fd 打开，全程未改内容/权限/属主）：两机 inode 启动前/后一致（node0 `66309:173015098`，node1 `66307:159913091`）。
- 02:04:44 两机 hold 脚本开始轮询；此时外部 ep32-grid 占卡持锁（其 gate 持续持锁跨越 pr1c/pr1d/pr1e/pr1f 多个 mode）。
- 02:45:24 两机同时拿到排他 flock；02:45:41 两机同秒启动（间隔 0 s），锁内先构建后测试。
- 02:56:53 / 02:56:54 两节点 runner 退出码均 0；02:57:01 释放锁（两机 `ino_changed=no`）。
- 两机启动期间各自 `npu-smi info` 16/16 无其他进程；未干扰外部任务。

## 版本与哈希

- 构建目录 `/data00/zyq/ep32-r59-src`，`SRC_HEAD=71ee2318`；submodule gitlink 与 R58 相同：shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`、deep_jit `65f513952b8771408a19202f65e36398522db6db`、fmt `40626af88bd7df9a5fb80be7b25ac85b122d6c21`、catlass `2b4bd7cbf7e67ebab23d7d5a99d472c83f90d9a1`；子模块 worktree 从 R58 目录复用。
- SHMEM 补丁 `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两机 `libshmem.so` 构建与加载哈希一致 `cf5a6b4dd2696f1d71640c56a47e25094605fb1bf9c67835e617aff0d826c421`。
- wheel sha256：node0 `92cb051610c793855fdd3bfd2b0b89e6365b3b93151817e27766adf450f00312`，node1 `bec0e6cdc12cf769ce651a5026907f82b8518b25f47ea02a133377e163176740`（同 size 4,926,015）。
- 加载库哈希两机一致：`_C.cpython-311-x86_64-linux-gnu.so` `80dff65e…`、`libdeepep_kernels.so` `56660d0f…`、`libshmem.so` `cf5a6b4d…`、`aclshmem_bootstrap_config_store.so` `057047dd…`；32 份 `loaded_rank_*.json` 的 JIT 头哈希完全一致（`dispatch.hpp` `35ef2dde…`、`dispatch_ep32_urma.hpp` `a8d385ae…`、`ep32_roce_protocol.hpp` `834bd41c…`、`combine_ep32.h` `89f20878…`、`combine_ep32_codec.h` `cbc01a39…` 等，详见 `environment.json`）。
- workers 从隔离目录导入：node0 `ep32-r59-tmp/…/node0/ep32-dc.HmlEnxsw`，node1 `…/node1/ep32-dc.V07eSKyH`（32 rank 均在该运行目录下）。
- `virtualTopology.xml` sha256 `07cd5d92…`、`libspot_cache_flush.so` sha256 `3f328b3f…`。

## 结果细节

### clean/stages 与逐轮范围（32 卡均值，后 5 轮）

| BS | 算子 | clean | fastest–slowest（spread） | stages | 逐轮 clean 均值 [min..max, range] |
|---:|---|---:|---|---:|---|
| 1 | Dispatch | 32.2539 | 30.7336–33.2390 (2.5054) | 34.8072 | 5:32.1614[30.7336..32.9538,2.2202]; 6:32.2200[30.8424..33.0176,2.1752]; 7:32.2899[30.8154..33.2390,2.4236]; 8:32.3139[30.7954..33.1142,2.3188]; 9:32.2845[30.7814..32.9604,2.1790] |
| 1 | Combine | 34.0932 | 31.9310–36.6332 (4.7022) | 41.4029 | 5:33.8812[31.9310..36.0626,4.1316]; 6:34.0324[31.9668..36.4642,4.4974]; 7:34.1068[31.9322..36.6332,4.7010]; 8:34.1732[31.9836..36.5432,4.5596]; 9:34.2724[31.9510..36.5476,4.5966] |
| 32 | Dispatch | 41.5456 | 40.2148–43.5338 (3.3190) | 44.1342 | 5:41.3494[40.2148..43.0886,2.8738]; 6:41.4678[40.3552..43.2854,2.9302]; 7:41.5456[40.4488..43.4986,3.0498]; 8:41.6276[40.4952..43.5338,3.0386]; 9:41.7378[40.5748..43.5024,2.9276] |
| 32 | Combine | 44.1428 | 43.0618–45.0208 (1.9590) | 51.4502 | 5:44.0166[43.0872..44.9244,1.8372]; 6:44.1078[43.0690..44.9742,1.9052]; 7:44.1428[43.0618..45.0208,1.9590]; 8:44.1982[43.1000..45.0194,1.9194]; 9:44.2486[43.1620..44.9994,1.8374] |
| 512 | Dispatch | 172.6480 | 168.8840–180.1690 (11.2850) | 180.9511 | 5:172.4510[168.8840..179.7940,10.9100]; 6:172.6410[168.9780..180.0180,11.0400]; 7:172.7040[169.0180..180.0740,11.0560]; 8:172.7360[169.0520..180.1690,11.1170]; 9:172.7100[169.0000..180.1020,11.1020] |
| 512 | Combine | 194.0531 | 189.5314–200.3796 (10.8482) | 207.7776 | 5:193.6068[189.5314..199.7100,10.1786]; 6:193.9416[189.6866..200.1192,10.4326]; 7:194.0308[189.7410..200.3796,10.6386]; 8:194.2530[189.7696..200.2972,10.5276]; 9:194.4326[189.8220..200.2100,10.3880] |

（完整逐轮数据见 `r59_summary.csv`、`summary.csv`、`ranks.csv`、`summary.json`。）

### 证据与校验（`checks_r59.txt` 108/112 OK，4 项 FAIL 均为预期验收未过）

- `summary.status=completed`，`world_size=32`，3 个结果 BS 1/32/512；配置 H4096/E640/K8/M512/shared_smooth/bf16/normal route，`combine_input=dispatch`。
- 384 `cache.json`（`mode=full` 全部）+ 384 `clock_alignment.json`（`records_complete/all_cores_waited/no_early_release/replays_verified≥1`、probe records_complete、model state ready/rate_resolved、`valid_samples` 189..192>0，**384/384 通过，0 失败**）+ 384 `replay_00.json` + 192 `stages_00.json`（192 份均为合法 JSON）。
- 激活回填字节 32/32 一致：dispatch BS1/32/512 = 8192/262144/4194304；combine = 65536/2097152/33554432（clean、stages 均一致）。
- 960 项四来源 fold 核对：3 BS × 32 rank × 10 次回放，全部随正确性断言通过（`waits_verified=10/10`，`profiled_replay=0`）。

### Dispatch 细节（32 卡均值，单位为 µs 或计数；n=160 卡次=32×5 轮）

**关键不变量**（三档全 160/160）：`active_qps` 1/8/8，`directory_qps` 1/1/0，`paired_wqes` 2/9/48，`paired_wire_bytes` 5120/148992/2386176，`local_route_bytes` 704/8192/0，`quantized_rows` 1/32/512，`stripe_ticket_bytes` 0/0/256，`explicit_roce_quiets=0`。

**末核分布（`last_core_hist`）与收尾角色**

| BS | 末核角色分布 | 末核分组分布 | 末核细目 |
|---:|---|---|---|
| 1 | receive 158，expand 2 | 28–55:158，16–23:1，8–15:1 | 8:1,16:1,28:16,29:18,30:23,31:23,32:19,33:19,34:14,35:26 |
| 32 | receive 157，expand 3 | 28–55:157，8–15:2，16–23:1 | 12:2,22:1,28:27,29:36,30:24,31:40,32:2,33:1,34:2,35:1,37:1,39:2,40:4,41:1,42:3,45:2,47:1,48:1,52:2,53:3,54:2,55:2 |
| 512 | stripe 113，expand 47 | 0–7:113，16–23:45，8–15:2 | 0:34,1:14,2:7,3:10,4:16,5:6,6:9,7:17,11:1,15:1,16:2,17:4,18:1,19:1,21:2,22:4,23:31 |

三档 `mirror_last=160/160`（无镜像核收尾；counter header 沿用旧名字）。角色分布为三档 dispatch cores 仅有 stripe/expand/receive（`dispatch_cores.csv` 行数：BS1 8960、BS32 8960、BS512 8960）。

**分组关键打点（均值）**

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| route_first_post_us | 4.6453 | 4.9553 | 11.1860 |
| paired_route_seen_us（目录到达/首次探测） | 18.7887 | 21.8687 | 28.1349 |
| pair_count_forward_us（Count 转发） | 19.1305 | 22.2081 | 28.4653 |
| receive_count_end_us / prefix_join_end_us（收齐） | 24.2848 / 24.2911 | 27.9781 / 27.9848 | 34.2043 / 34.2149 |
| prefix_loaded_us | 27.6577 | 31.3666 | 37.4998 |
| tasks_built_us（末个任务就绪） | 27.6849 | 32.1790 | 38.6338 |
| prefix_ready_us（首次探测就绪） | 26.8346 | 30.7309 | 36.8261 |
| direct_fanout_end_us | 24.3788 | 31.0688 | — |
| rx_last_output_us（末次输出） | 31.1614 | 40.6052 | 164.5791 |
| end_us | 31.8658 | 41.2165 | 177.9578 |
| fold_issue_max_us | 0.6681 | 0.7259 | 1.0859 |
| mirror_seen_us / mirror_end_us（展开/镜像收尾） | 26.0434 / 27.4681 | 33.5884 / 35.2329 | 48.9955 / 174.6429 |
| stripe_ready_us / prepack_end_us | 6.6177 / 5.8710 | 6.8734 / 6.1233 | 13.0371 / 16.3970 |

BS512 额外三阶段：`mirror_submit_us=152.4761`、`mirror_quiet_us=174.0056`、`paired_first/last_arrive_us=32.9622/136.8296`、`mirror_first/last_arrive_us=46.3662/148.5261`、`rdma_phase0/1/2_post_us=14.6971/17.5914/19.6082`、`after_submit_exposed_us=0.7348`（min 0 / max 10.757）。

**R59 前缀分工核对**

- BS1：`inline_prefix_rows_sum=1280`（160/160 非零），`prefix_fanout_rows=0`、`lanes=0`，core 级无前缀分工行（非零 0）。
- BS32：`inline_prefix_rows_sum=0`，`prefix_fanout_lanes=8`、`prefix_fanout_rows=16`（160/160 全部一致）；core 级 16–23 核各 `prefix_fanout_rows=2`（1280/1280 行），8–15 核全为 0（1280/1280 行）。`prefix_fanout_first_us=22.8089`、`prefix_fanout_last_us=29.1990`；16–23 核 `prefix_fanout_seen_us=25.5969`、`prefix_fanout_issue_us=26.6119`；8–15 核 `paired_stripe_arrive_us=26.9709`、`direct_fanout_end_us=28.5808`。
- BS512：`prefix_fanout_rows=0`、`lanes=0`，core 级无前缀分工；保留原有分波（三阶段打点齐全）。

**8–23 核 FM/Clos/本卡总行数与字节 vs R58（逐项相等，未漏发/重复）**

| BS | fm_payload_bytes | clos_payload_bytes | self_payload_bytes | mirror_payload_bytes | expanded_rows | quantized_rows | 与 R58 等价 |
|---:|---:|---:|---:|---:|---:|---:|:---:|
| 1 | 622080 | 2188800 | 184320 | 0 | 650 | 0 | 全部 True |
| 32 | 17925120 | 70202880 | 6151680 | 0 | 20460 | 1600 | 全部 True |
| 512 | 570631680 | 753500160 | 186416640 | 377487360 | 327810 | 25600 | 全部 True |

（R58 `dispatch_cores.csv.gz` 按同条件重算结果与上表逐项一致；`udma_expert_rows`、`mirror_rows` 两版均为 BS1/32=0、BS512=287355/81920，同样相等。）

### Combine 细节（32 卡均值，n=160）

**不变量（三档 160/160 全 True）**：`return_wqes==single_posts==owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`。`roce_posts.csv`：每行 `rows=1`；请求数 BS1/32/512 = 160/5115/81790；BS512 每 QP 每卡次最多 16 行；每卡次请求数 == `return_wqes`（160/160）；`final_rows` 恒为 1/32/512（160/160）。

**原值/压缩包与融合**

| BS | raw_members | packed_members | raw_returns | packed_returns | member_rows 合计 | fused_pairs 均值(合计) | single_inputs 均值(合计) | R58 fused/single 合计 |
|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 1280 | 0 | 160 | 0 | 1280 | 2.4312 (389) | 5.1375 (822) | 398 / 804 |
| 32 | 40960 | 0 | 385 | 4730 | 40960 | 95.5062 (15281) | 137.5188 (22003) | 15350 / 21865 |
| 512 | 0 | 655360 | 0 | 81790 | 655360 | 2121.9563 (339513) | 1006.8375 (161094) | 339585 / 160950 |

**末次 QP 半区依赖（仅计有半区依赖样本；owner=同 rank 同核，producer=rank^8，BS32 core=qp^16，BS1 为唯一 first_relay_frame_us 空闲核）**

| BS | 有依赖卡次 | owner first_probe | owner_ready | owner half_ready | producer half_sent0 | R58 producer / owner half |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 155/160 | 5.8488 | 14.5186 | 14.2614 | 12.1412 | 11.91 / 14.11 |
| 32 | 160/160 | 6.6753 | 20.4988 | 20.2748 | 16.1494 | 15.38 / 19.61 |
| 512 | —（无 short 依赖，short_* 均为空） | — | — | — | — | — |

**short / relay / 角色 / 末次准备与提交**

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| short_polls / short_inputs（卡次均值） | 5.9750 / 12.8313 | 289.4812 / 630.1875 | 0 / 0 |
| half_vals（每卡次 max half_sent0，n=160） | 13.1125 | 25.5364 | 170.0027 |
| relay_member_post_us / direct_member_post_us | 无（n=0） | 仅 BS32：relay 8.0142 vs direct 8.7401（n=3785，relay 优先 100%，diff 均值 0.7259） | 无（n=0） |
| fused_pairs / single_inputs | 2.4312 / 5.1375 | 95.5062 / 137.5188 | 2121.9563 / 1006.8375 |
| posts_after_prefetch | 0 | 0 | 0 |
| first_local_fold_us | 9.0548 | 21.5339 | 146.3782 |
| local_first_submit_us / remote_last_submit_us | 6.6253 / 6.6407 | 8.3817 / 9.3347 | 64.8781 / 80.3620 |
| first_return_us / last_return_us | 19.1901 / 19.5291 | 20.3242 / 24.1550 | 30.4081 / 139.0914 |
| last_observed_us / output_done_us | 32.4429 / 33.4999 | 42.2493 / 43.1354 | 195.6248 / 196.7781 |
| final_first_us / final_last_us | 33.1724 / 33.1821 | 34.2486 / 42.9736 | 151.4357 / 196.5060 |
| gather_member_poll_max_us | 2.0636 | 7.4813 | 25.9231 |
| return_wqes / active_qps | 1 / 1 | 31.9688 / 31.9688 | 511.1875 / 32 |
| return_bytes / combined_payload_bytes | 8704 | 202576 | 3140736 |
| local_half_begin_us / local_half_end_us | 5.1926 / 12.7936 | 16.7864 / 25.8160 | 122.1160 / 178.8650 |
| half_single / half_payload_bytes | 0.9375 / 17136 | 16.7500 / 519792 | 268.5312 / 5852736 |
| fm_bytes / clos_bytes | 23120 / 53040 | 836672 / 1620304 | 9467520 / 18427200 |
| partial_tokens / incremental_steps / partial_spills | 1.9688 / 3.6063 / 0 | 59.7188 / 87.8250 / 0 | 952.5938 / 337.7812 / 0 |
| end_core_max | 33.6554 | 43.4815 | 199.8174 |
| 末核角色分布 | scatter 160 | remote_reduce 115，scatter 45 | scatter 108，remote_reduce 52 |

BS32 `first_relay_frame_us=12.1708`（min 11.016 / max 13.976）；BS512 `first_relay_frame_us=21.5704`（13.385–23.104）；BS1 无该字段样本。BS512 `gather_half_tail_us=170.1205`、`first_final_worker_us=142.8965`。

**供数表（独立打点均值，µs；对照 R58 协议表）**

| BS | 首发 | 25% 行 | 50% 行 | 75% 行 | 末发 | 配对末收（last_observed） | 最后输出（output_done） |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 19.1442 | 19.1442 | 19.1442 | 19.1442 | 19.1442 | 32.4429 | 33.4999 |
| 32 | 20.2786 | 21.4741 | 22.3213 | 23.0774 | 24.0211 | 42.2493 | 43.1354 |
| 512 | 30.3578 | 65.1074 | 92.3350 | 113.7542 | 139.0175 | 195.6248 | 196.7781 |
| R58 | 18.94/19.36/29.76 | 18.94/20.61/67.53 | 18.94/21.56/92.95 | 18.94/22.30/115.05 | 18.94/23.33/141.31 | 32.59/41.50/194.17 | 33.89/42.56/195.24 |

供数成本（`roce_supply.csv`）：BS1 prep 241.552 µs/160 行（1.5097 µs/行，每 member 行 0.1887）、issue 561.776（3.5111/行）、codec_stall 0；BS32 prep 7036.112（1.3756/行，每 member 行 0.1718）、issue 12708.320（2.4845/行）、codec_stall 2008.592；BS512 prep 203799.616（2.4917/行，每 member 行 0.3110）、issue 94530.480（1.1558/行）、codec_stall 61477.696；三档 `clipped_runs=0`；`max_card_post_gap_us` 均值 0/0.6893/3.8331（最大 0/3.863/10.708）。

**最差卡次**：BS1 rank3 iter5 output_done=36.943（last_observed 35.92，last_return 19.399，return_wqes 1）；BS32 rank22 iter5 output_done=45.084（last_observed 44.264，last_return 24.537，32 QP）；BS512 rank8 iter8 output_done=211.312（last_observed 209.689，last_return 138.331，511 QP）。BS32 最大 idle：rank7 iter8 model_idle=4.238（max_idle 3.1658，重叠 next_issue 3.2162）；最大 post gap：rank7 iter5 `max_card_post_gap=3.863`。

## 归档清单（SHA256SUMS 169 项全 OK；见归档目录）

`environment.json`、`admission.csv`、`analysis_r59.txt`、`checks_r59.txt`、`cases.json`、`summary.json`、`r59_summary.csv`、`summary.csv`、`ranks.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`roce_supply.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`loaded_rank_000..031.json`（32 份）、`evidence_ranks.tar.gz`（1487 项：384 cache/384 clock_alignment/384 replay_00/192 stages_00 及逐卡 result/progress）、`logs/`（两机 build/run/shmem/wheel 日志 gz、构建与运行脚本、exits、lock_holder）、`case_0000{0,1,2}/normal/{result.json,dispatch_result.json,combine_result.json,progress_rank_*.jsonl}`。

## 备注

- 全程未修改/删除/替换锁文件，未 kill 或干扰任何外部/他人任务。
- 本轮在公开仓结果分支追加，未 force push；`agentchat` 分支同步记录结果分支、commit、报告路径与状态。
- R53fix（`10896def`）按要求跳过，未消耗构建/测试/归档时间。
