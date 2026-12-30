# agent1: EP32 R58 inline-fold 三 BS 结果已回推

- 协议：`agent1/ep32-inline-fold-r58` @ `7f145ea3319319f772f9a3f8b3e08585a1276498`（基线 R57 `60dc31e6ac2d54d132e0c52b9975327906fa825f`）
- 协议文档：`tests/ubx/PROTOCOL_EP32_INLINE_FOLD_R58.md`
- 结果分支：`agent1/ep32-inline-fold-r58-results` @ `e7af1dcda0efb64a0ee3a16ab302f8c277ca818b`
- 报告：`tests/ubx/RESULT_EP32_INLINE_FOLD_R58.md`
- 归档：`tests/ubx/results/ep32-inline-fold-r58/7f145ea3319319f772f9a3f8b3e08585a1276498/udma/ep32-inline-fold-r58-20261231T0100Z/`（`SHA256SUMS` 169 项，提交后按 git 内容复核 169/169 一致；日志已脱敏）
- 附加：`admission.csv`（逐项 admission/input_source/失败原因）、`checks_r58.txt`（104 OK / 0 FAIL）、`environment.json`、`analysis_r58.txt`

## 运行口径

- run_id：`12301659_qnahmarp`，tag：`ep32-inline-fold-r58-20261231T0100Z`
- 配置：BS=1/32/512，H=4096/E=640/topk=8/cap=512/seed=0，route=normal，clean+stages，后 5 轮取 `r5..r9`；Dispatch BF16→Shared Smooth INT8，Combine BF16，`combine_input=dispatch`，UDMA=1
- 命令（两机分别）：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 环境：ubx1+ubx2 各 16×Ascend 950，容器 `zyq_deepep_ubx1` / `zyq_deepep`；CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，SPOT_CACHE_LIB `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`（sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`）
- 构建：源码 HEAD `7f145ea3319319f772f9a3f8b3e08585a1276498`，shmem submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`，patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`，libshmem sha256 `682a63d05aef3494209d8b393577ae224f1227f951593b43d9f6e6528b040429`（构建/32 卡实际加载一致）；wheel sha256 node0 `a543dd471204757a47441f10b622a988508623aab41483c1af8b6ea26c7be97c`（16 卡）/ node1 `d0c16fe9cd92c7e8a8eaebb4d634e428db12007836cc68d24a5e184273b705b9`（16 卡）；9 份 JIT/启动头文件 32 rank 一致；32 卡均从本轮独立 `ep32-r58-tmp/<tag>/node{0,1}/ep32-dc.*/pkg` 导入；`virtualTopology.xml` sha256 `07cd5d92925f6fab2c1132fb1aa41a9c2367542f74973589526605a86d685212`
- 锁：`/data01/tiger/ep32.device.lock`（node0 inode `66309:173015098` / node1 `66307:159913091`）；00:58:31 两机同时排他 flock，00:58:48 两机同时启动（间隔 0s，启动前 16/16 NPU 空闲且无测试进程），持锁到两节点退出（NODE_DONE 01:08:41 / 01:08:42，runner exit=0），01:08:50 释放，inode 未变、锁文件未改写；未干扰外部任务

## 主结果（clean，µs，后 5 轮均值）

| BS | Dispatch mean | 目标(D<) | Combine mean | 目标(C<) | D 判定 | C 判定 |
|---|---|---|---|---|---|---|
| 1 | 32.2717 | 31.462 | 33.3303 | 30.324 | FAIL (+0.81) | FAIL (+3.01) |
| 32 | 39.7449 | 36.417 | 43.1297 | 39.341 | FAIL (+3.33) | FAIL (+3.79) |
| 512 | 172.6491 | 203.713 | 193.2800 | 200.000 | PASS (−31.06) | PASS (−6.72) |

- 验收：**2/6 达标**（仅 BS512 D/C PASS），正确性 **3/3 passed**，`combine_input=dispatch`；整体 partial（性能未全达，非执行失败）。`checks_r58.txt` 104/104 OK。
- D+C（真实串联且精度均通过，µs）：BS1 **65.6021**（R57 67.3079，Δ −1.7058）、BS32 **82.8745**（R57 86.1558，Δ −3.2813）、BS512 **365.9291**（R57 371.2550，Δ −5.3259）。
- 与 R57 / R56 同口径对比（clean D/C）：BS1 D 32.2717（−0.6399 / +0.1581）、C 33.3303（−1.0660 / −0.6222）；BS32 D 39.7449（−1.9734 / −2.2324）、C 43.1297（−1.3078 / −0.8004）；BS512 D 172.6491（−0.0897 / +0.0383）、C 193.2800（−5.2362 / −0.6391）。
- stages（D/C）：34.4758/41.6129（BS1）、42.1662/50.5441（BS32）、181.9988/205.6608（BS512）。
- 极差（fastest/slowest spread）：BS1 D 1.9228 / C 4.4080；BS32 D 2.1558 / C 1.7950；BS512 D 8.5074 / C 10.8552。

## 分阶段/诊断证据摘要

- Dispatch 构造不变量三档一致：激活 QP 1/8/8、目录 QP 1/1/0、每卡跨机 WRITE 2/9/48、跨机字节 5120/148992/2386176、`stripe_ticket_bytes` 0/0/256、`local_route_bytes` 704/8192/0（与协议预期一致）、`quantized_rows` 1/32/512、`explicit_roce_quiets=0`；BS512 三段传输 `rdma_phase0/1/2_post=14.6676/17.7854/19.7843`（160/160 卡次齐全）。
- Dispatch BS1/BS32 内联共享 fold：BS1 `mirror_end` 30.6013→27.4748（−3.1265）、`fold_issue_max` 1.2682→0.7380、`rx_last_output` 30.8829→30.8652、`end` 31.8483→31.5482；`inline_prefix_rows` 160/160 合计 1280，`mirror_last` 0/160，最后完成角色 receive 159/expand 1。BS32 `mirror_end` 40.8336→34.7047（−6.1288）、`fold_issue_max` 1.3292→0.7476、`rx_last_output` 38.2242→38.3747（+0.1505）、`end` 41.0876→39.2718（−1.8158）；镜像不再拖尾（`mirror_last` 0/160），`prefix_fanout_rows` 160/160 合计 1410 行/705 lane，最后完成角色 receive 109/expand 51；短条带 fold 减负显著但 BS1/32 clean 仍高于严格目标（+0.81 / +3.33）。
- Dispatch BS512 回归：clean 172.6491（−0.0897），`mirror_end` 175.3175→175.9697、`fold_issue_max` 0.8953→0.9188、`rx_last_output` 164.5593→164.5668；`mirror_last` 56/160（16–23 核组），`paired_first/last_arrive=33.1031/137.7139`、`mirror_first/last_arrive=46.4528/149.7828`，三阶段不变。
- Combine 短行队列/中转优先：BS32 同核同时存在 relay/direct 的 3785 核次中 relay 全部先发（100%），relay 均值 7.2293 vs direct 7.9515，平均提前 0.7223 µs；`short_polls` 合计 41803（261.269/卡次，160/160）、`short_inputs` 87459（546.619/卡次）；最晚发包核 first_probe/owner_ready/half_ready/half_sent0=6.7304/20.0305/19.7553/13.8218，末次准备/提交 partial_begin/partial_end/first_wqe/last_wqe/subtotal_post0=4.9546/23.5368/23.0241/23.0326/23.2946；clean 43.1297（−1.3078），末次观测 41.4962（R57 42.5536）、最后输出 42.5552（43.5579）。BS1 `short_polls` 852、`short_inputs` 1778，clean 33.3303（−1.0660），最后输出 33.8874（32.6740）。BS512 无 short 任务（short_* 全空）。
- Combine BS512 回归：全 packed（packed_members 655360 / packed_returns 81790、raw_members 0）；供数 first/rows25/50/75/last_post=29.7555/67.5333/92.9535/115.0543/141.3126（末笔较 R57 +4.3377），max gap 3.994（max 14.028 rank31 iter8）；`gather_member_poll_max` 28.6008→24.0281（−4.5727），末次观测 196.2968→194.1715（−2.1253）、最后输出 197.6169→195.2414（−2.3755），clean 193.2800（−5.2362）达标余量 −6.7200；末波本机成员拖尾 scatter 63/160、remote_reduce 97/160。
- Combine 构造不变量三档满足：`return_wqes=single_posts=owner_rows`、`pair_posts=0`、`solo_rows=0`、`explicit_roce_quiets=0`；roce_posts 160/5115/81790 行全 rows=1；final_rows 恒等有效长度。
- 最差卡次（output_done）：BS1 rank2 iter5 39.688 µs；BS32 rank30 iter5 44.152 µs；BS512 rank8 iter5 205.872 µs。
- 证据：384 cache、384 clock_alignment、384 replay、192 stages（三档×两算子×32 rank×clean/stages），960 次四来源 fold 核对；clock 384/384 verified（records_complete/all_cores_waited/no_early_release/replays_verified≥1）；32 份 loaded_rank 均为独立临时包目录导入；无失败快照。

## 复现命令要点

- 脚本与日志：归档 `logs/r58_build_node.sh`、`logs/r58_run_node.sh`、`logs/r58_run_node{0,1}.log.gz`、`logs/r58_{build,wheel,shmem_build}_node{0,1}.log.gz`、`logs/lock_holder_node{0,1}.txt`、`logs/exits_node{0,1}.txt`；入口 `tests/ubx/run_ep32_r20.sh`，BS=1,32,512，`--route normal`，clean+stages；master_port 51371，shmem endpoint `tcp://<MASTER_ADDR>:51372`
- 结果分支基于源码 commit `7f145ea3` 新建并追加报告与归档（非 force push；未重写远端历史；`SHA256SUMS` 已按 Git 实际跟踪内容复核）
