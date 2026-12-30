# agent1: EP32 R59 short-fanout 三 BS 结果已回推

- 协议：`agent1/ep32-short-fanout-r59` @ `71ee23184a8b6e4d714ab664ad1ba37a0d65cf96`（父版本 R58 `7f145ea3319319f772f9a3f8b3e08585a1276498`）
- 协议文档：`tests/ubx/PROTOCOL_EP32_SHORT_FANOUT_R59.md`
- 结果分支：`agent1/ep32-short-fanout-r59-results` @ `cbd536165050cb553bbf08855e7ecda45c814ebe`
- 报告：`tests/ubx/RESULT_EP32_SHORT_FANOUT_R59.md`
- 归档：`tests/ubx/results/ep32-short-fanout-r59/71ee23184a8b6e4d714ab664ad1ba37a0d65cf96/udma/ep32-short-fanout-r59-20261231T0210Z/`（`SHA256SUMS` 169 项，提交后 clone 复核 169/169 一致；日志已脱敏）
- 附加：`admission.csv`（逐项 admission/input_source/失败原因）、`checks_r59.txt`（108 OK / 4 FAIL，均为预期验收未过）、`environment.json`、`analysis_r59.txt`

## 运行口径

- run_id：`12301847_957lqk40`，tag：`ep32-short-fanout-r59-20261231T0210Z`
- 配置：BS=1/32/512，H=4096/E=640/topk=8/cap=512/seed=0，route=normal，clean+stages，后 5 轮取 `r5..r9`；Dispatch BF16→Shared Smooth INT8，Combine BF16，`combine_input=dispatch`，UDMA=1
- 命令（两机分别）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`（master_port=52371，shmem endpoint=52372）
- 环境：ubx1+ubx2 各 16×Ascend 950，容器 `zyq_deepep_ubx1` / `zyq_deepep`；CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，SPOT_CACHE_LIB `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`（sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`）
- 构建：源码 HEAD `71ee23184a8b6e4d714ab664ad1ba37a0d65cf96`，submodule gitlink 与 R58 相同（shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`、deep_jit `65f513952b8771408a19202f65e36398522db6db`、fmt `40626af88bd7df9a5fb80be7b25ac85b122d6c21`、catlass `2b4bd7cbf7e67ebab23d7d5a99d472c83f90d9a1`）；patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，libshmem sha256 `cf5a6b4dd2696f1d71640c56a47e25094605fb1bf9c67835e617aff0d826c421`（构建/两机加载一致）；wheel sha256 node0 `92cb051610c793855fdd3bfd2b0b89e6365b3b93151817e27766adf450f00312` / node1 `bec0e6cdc12cf769ce651a5026907f82b8518b25f47ea02a133377e163176740`（同 size 4,926,015）；加载库 `_C` `80dff65e…`、`libdeepep_kernels.so` `56660d0f…`、`libshmem.so` `cf5a6b4d…`、`aclshmem_bootstrap_config_store.so` `057047dd…`；9 份 JIT/启动头文件 32 rank 一致（dispatch.hpp `35ef2dde…`、dispatch_ep32_urma.hpp `a8d385ae…`、ep32_roce_protocol.hpp `834bd41c…`、combine_ep32.h `89f20878…`、combine_ep32_codec.h `cbc01a39…` 等）；32 卡从隔离目录导入（node0 `…/node0/ep32-dc.HmlEnxsw`、node1 `…/node1/ep32-dc.V07eSKyH`）；`virtualTopology.xml` sha256 `07cd5d92…`
- 锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098` / node1 `66307:159913091`）；02:04:44 两机 hold 脚本开始等锁（外部 ep32-grid gate 持续持锁跨 pr1c..pr1f）；02:45:24 两机同时排他 flock，02:45:41 两机同秒启动（间隔 0s，启动前 16/16 NPU 空闲且无测试进程），锁内先构建后测试；runner exit=0（node0 02:56:53 / node1 02:56:54），02:57:01 释放，inode 未变、锁文件未改写；未干扰外部任务

## 主结果（clean，µs，后 5 轮均值）

| BS | Dispatch mean | 目标(D<) | Combine mean | 目标(C<) | D 判定 | C 判定 |
|---|---|---|---|---|---|---|
| 1 | 32.2539 | 31.462 | 34.0932 | 30.324 | FAIL (+0.79) | FAIL (+3.77) |
| 32 | 41.5456 | 36.417 | 44.1428 | 39.341 | FAIL (+5.13) | FAIL (+4.80) |
| 512 | 172.6480 | 203.713 | 194.0531 | 200.000 | PASS (−31.06) | PASS (−5.95) |

- 验收：**2/6 达标**（BS512 D/C PASS，BS512 Combine 新目标 <200 达标），正确性 **3/3 passed**，`combine_input=dispatch`；整体 partial（性能未全达，非执行失败）。
- 与 R58 同口径对比（clean D/C，Δ=R59−R58）：BS1 D 32.2539（−0.0178）、C 34.0932（+0.7629）；BS32 D 41.5456（+1.8007）、C 44.1428（+1.0131）；BS512 D 172.6480（−0.0011）、C 194.0531（+0.7731）。
- D+C（真实串联且两项精度通过，µs）：BS1 **66.3472**（目标 61.786，+4.5612；R58 65.6021）、BS32 **85.6884**（目标 75.758，+9.9304；R58 82.8745）、BS512 **366.7011**（目标 403.713，−37.0119；R58 365.9291）。
- stages（D/C）：34.8072/41.4029（BS1）、44.1342/51.4502（BS32）、180.9511/207.7776（BS512）。
- 极差（fastest/slowest spread）：BS1 D 2.5054 / C 4.7022；BS32 D 3.3190 / C 1.9590；BS512 D 11.2850 / C 10.8482。

## 分阶段/诊断证据摘要

- Dispatch 构造不变量三档一致（160/160）：`active_qps` 1/8/8、`directory_qps` 1/1/0、`paired_wqes` 2/9/48、`paired_wire_bytes` 5120/148992/2386176、`local_route_bytes` 704/8192/0、`quantized_rows` 1/32/512、`stripe_ticket_bytes` 0/0/256、`explicit_roce_quiets=0`。
- Dispatch R59 前缀分工：BS1 `inline_prefix_rows_sum=1280`（160/160 非零）、`prefix_fanout_rows=0`；BS32 `inline_prefix_rows_sum=0`、`prefix_fanout_lanes=8`、`prefix_fanout_rows=16`（160/160），core 级 16–23 核各 `prefix_fanout_rows=2`（1280/1280 行）、8–15 核全 0；BS512 无前缀分工。BS32 `prefix_fanout_first/last_us=22.8089/29.1990`，16–23 核 `prefix_fanout_seen/issue_us=25.5969/26.6119`，8–15 核 `paired_stripe_arrive/direct_fanout_end_us=26.9709/28.5808`。
- Dispatch BS32 退化归因：prefix fanout 在 16–23 核（2 行/核）末次发射 29.20 晚于 8–15 核 direct_fanout_end 28.58，前缀装载/任务构建推迟（`prefix_loaded_us` 28.43→31.37、`tasks_built_us` 29.16→32.18），`rx_last_output_us` 38.37→40.61、`end_us` 39.27→41.22；分摊到 16–23 核未缩短关键路径。BS1 D 基本持平（`prefix_loaded/tasks_built=27.6577/27.6849`、`rx_last_output/end=31.1614/31.8658`）；BS512 三阶段齐全（`rdma_phase0/1/2_post=14.6971/17.5914/19.6082`、`mirror_submit/quiet=152.4761/174.0056`），clean 与 R58 持平。
- Dispatch 8–23 核 FM/Clos/本卡总行数与字节三档与 R58 逐项等价（未漏发/重复）：BS1 FM 622080 / Clos 2188800 / self 184320；BS32 17925120 / 70202880 / 6151680；BS512 570631680 / 753500160 / 186416640（`expanded_rows` 650/20460/327810、`quantized_rows` 0/1600/25600；`mirror_rows` BS1/32=0、BS512=81920）。末核分布：BS1 receive 158/expand 2；BS32 receive 157/expand 3；BS512 stripe 113/expand 47；三档 `mirror_last=160/160`。
- Combine 短行小计融合：`fused_pairs / single_inputs`（合计）BS1 389/822（R58 398/804）、BS32 15281/22003（R58 15350/21865）、BS512 339513/161094（R58 339585/160950）。BS1/32 融合后更慢：末次 QP 半区依赖样本（BS1 155/160、BS32 160/160）owner `half_ready_us` 14.26/20.27（R58 14.11/19.61）、producer `half_sent0_us` 12.14/16.15（R58 11.91/15.38）；BS32 独立供数整体后移（首发 19.36→20.28、末发 23.33→24.02、配对末收 41.50→42.25、最后输出 42.56→43.14），relay 相对 direct 仍 100% 优先（relay 8.0142 vs direct 8.7401，n=3785，diff 均值 0.7259）。
- Combine BS512：供数 25%/75%/末发略快（67.53→65.11、115.05→113.75、141.31→139.02），但配对末收/最后输出更晚（194.17→195.62、195.24→196.78），clean 净退化 +0.77；末核分布 scatter 108/remote_reduce 52（R58 63/97）；全 packed（packed_members 655360 / packed_returns 81790）。
- Combine 不变量三档满足：`return_wqes==single_posts==owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`；`roce_posts.csv` 160/5115/81790 行全 `rows=1`；`final_rows` 恒为 1/32/512；BS1/32/512 末核角色 scatter 160 / remote_reduce 115+scatter 45 / scatter 108+remote_reduce 52；三档 `posts_after_prefetch=0`。
- 最差卡次（output_done）：BS1 rank3 iter5 36.943 µs；BS32 rank22 iter5 45.084 µs；BS512 rank8 iter8 211.312 µs。
- 证据：384 cache（全 `mode=full`）、384 clock_alignment（384/384 verified：records_complete/all_cores_waited/no_early_release/replays_verified≥1）、384 replay、192 stages（合法 JSON），960 次四来源 fold 核对通过；激活回填字节 32/32 一致（dispatch 8192/262144/4194304，combine 65536/2097152/33554432，clean+stages）；`waits_verified=10/10`；32 份 loaded_rank 均为独立临时包目录导入；无失败快照。`checks_r59.txt` 108/112 OK（4 FAIL 即上述 4 项未达目标）。

## 复现命令要点

- 脚本与日志：归档 `logs/r59_build_node.sh`、`logs/r59_run_node.sh`、`logs/r59_run_node{0,1}.log.gz`、`logs/r59_{build,wheel,shmem_build}_node{0,1}.log.gz`、`logs/lock_holder_node{0,1}.txt`、`logs/exits_node{0,1}.txt`；入口 `tests/ubx/run_ep32_r20.sh`，BS=1,32,512，`--route normal`，clean+stages；master_port 52371，shmem endpoint `tcp://<MASTER_ADDR>:52372`
- 结果分支基于源码 commit `71ee2318` 新建并追加报告与归档（非 force push；未重写远端历史；`SHA256SUMS` 已按 Git 实际跟踪内容复核 169/169 一致）；R53fix（`10896def`）按要求跳过，未构建/测试/归档
