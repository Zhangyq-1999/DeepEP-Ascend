# EP32 First-Wave R41 结果报告（ubx1+ubx2，2×16 Ascend 950）

- 协议：`tests/ubx/PROTOCOL_EP32_FIRST_WAVE_R41.md`（R41）
- Agent：agent1
- 目标分支/提交：`agent1/ep32-first-wave-r41` @ `214c3ed3113acc636591c332183b21886a4d6629`（`perf(ep32): batch first-wave members on URMA and acquire paired counts in one pass`）
- 运行：两个独立启动器并行启动，`MASTER_PORT=33891`，shmem endpoint `33892`，`ep32-first-wave-r41-20261230T1015Z`，benchmark run `12300218_xq7baqkl`，32 ranks
- 时间：2026-12-30 10:18:18 → 10:33:53 CST，两机 runner 均 exit 0
- 结果归档：`tests/ubx/results/ep32-first-wave-r41/214c3ed3113acc636591c332183b21886a4d6629/udma/ep32-first-wave-r41-20261230T1015Z/`
- 原始数据：`combine_cores.csv.gz`、`dispatch_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、逐核/逐批 CSV 与 1472 文件 evidence tar

## 结论

- 正确性：BS 1 / 32 / 512 **全部 passed**，Dispatch 精度通过，Combine 使用真实 dispatch 输出（`combine_input=dispatch`），两算子 `operator_status=passed`，`errors=[]`，无失败/部分通过，无需 `admission.csv`。
- 性能：本轮通过 **1/6**（仅 BS512 Dispatch 达标）；BS512 Combine 相对 R40 **-30.705 µs**，仍高于目标 +20.356 µs；BS1/BS32 双算子及 BS512 Combine 未达标。小批量 Combine 相比 R40 略退化（+1.145 / +1.282 µs）。
- 等待门禁：两机 16/16 NPU 在启动前被外部任务占用（ep32-grid 及另一外部 benchmark），只读观察未干扰；10:18:18 CST 两机同时 16/16 空闲后立即并发启动。

## 1. Clean 性能总表（tail 5）

| BS | operator | mean µs | spread µs | R40 mean µs | Δ vs R40 | target µs | margin | 结论 |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | dispatch | 34.5449 | 1.9040 | 37.0113 | −2.4664 | <31.462 | +3.0829 | FAIL |
| 1 | combine | 50.9033 | 9.9350 | 49.7583 | +1.1450 | <30.324 | +20.5793 | FAIL |
| 32 | dispatch | 43.4798 | 1.5944 | 44.1087 | −0.6289 | <36.417 | +7.0628 | FAIL |
| 32 | combine | 61.5085 | 6.4496 | 60.2265 | +1.2820 | <39.341 | +22.1675 | FAIL |
| 512 | dispatch | 172.3410 | 6.5942 | 172.8433 | −0.5023 | <203.713 | −31.3720 | PASS |
| 512 | combine | 245.2548 | 10.5388 | 275.9573 | −30.7025 | <224.899 | +20.3558 | FAIL |

- stages 均值：Dispatch `36.6985 / 46.4087 / 182.8080`，Combine `59.1124 / 69.4260 / 259.6203`（R40：Dispatch `38.7361 / 47.0500 / 184.4477`，Combine `58.7263 / 69.4271 / 290.7786`）。
- D+C 同卡参考：`85.4482 / 104.9883 / 417.5958`（fastest `79.0866 / 101.9572 / 412.1600`，slowest `88.8708 / 108.6556 / 423.5186`；R40 `86.7696 / 104.3352 / 448.8006`）。仅 BS512 Dispatch 单项通过，不构成两项均通过的联合项。
- BS1/BS32 Combine 仍高于 R37 参考 `48.1176 / 59.3497`；BS512 Dispatch 比 R32 最优 `171.073` 慢 `+1.268 µs`。

## 2. BS1 / BS32 专项

- BS1：首个实际 RoCE post 均值 `28.1552 µs`（min `21.739` / max `33.135`；R40 `27.8295`，+0.33）；`last_quiet_us=51.0747`（R40 `50.4889`，+0.59）；`output_done_us=43.6347`（R40 `43.3539`）。
- BS32：首个 post 均值 `24.9916 µs`（min `17.408` / max `31.642`；R40 `24.7609`，+0.23）；`last_quiet_us=61.2974`（R40 `61.1725`，+0.12）；`output_done_us=56.6214`（R40 `55.3369`）。
- Fold 读取：`first_local_fold_us` BS1 均值 `9.5593`（max `11.228`）；BS32 首次 `36.127`（max `45.728`）、第二 slot `41.3755`（max `51.629`）。两次 fold 读取未带来首 post/combine 的结构性前移（BS1/32 Combine 均略慢于 R40）。
- BS32 rank 5 QP17：tail 5 全部轮 `cross_host_rdma_bytes / local_rows / return_runs_1..3 / return_payload_bytes / expert_read_bytes / packed_members / helper_rows` 均为 0（5/5 轮）；rank5 `active_qps==return_qps=31/31`、`owner_rows=31`、`return_bytes=190464`。
- `active_qps==return_qps`：480/480 个 tail5 rank-轮均相等。BS1 最后输出核始终 core0 `remote_reduce`；BS32 最后输出核覆盖 31 个不同核，全部 `remote_reduce`。

## 3. BS512 Combine

### 3.1 关键路径与预读

- remote_reduce 核计时均值：`member_poll_ticks_us=36.0175`（R40 `47.3591`，−11.34）、`stage_fence_ticks_us=26.2553`（R40 `24.6911`，+1.56）、`encode_ticks_us=3.7246`（R40 `3.1468`，+0.58）。轮询等待明显下降，但写回等待/编码等待小幅上升。
- tail 口径：`remote_last_submit_us=122.8799`（R40 `156.9299`，−34.05）、`gather_half_tail_us=200.7831`（R40 `231.8121`，−31.03）、`last_member_helper_us=110.1168`（R40 `111.0224`，−0.91）；`gather_member_poll_max_us=45.0351`。
- 预读命中：owner `289.7563`、relay `236.1188`、ready `440.6000`，命中率 **83.78%**（R40 `59.28%`，+24.50 pp）。
- 远程 helper：候选 `1570.5938`，packed `1567.1437`，late `3.45`（R40 为全命中 late 0）；`member_helper_packed_rows=2747.4688`、`member_helper_late_rows=6.0438`。

### 3.2 压缩、字节与分批

- owner：`packed_returns 509.4375 + raw_returns 1.75 = 511.1875`（三档 160/160 个 rank-轮均满足 `cross_host_rdma_bytes = return_payload_bytes + 32 × return_runs`）。
- member：`packed_members 3187.8625 + raw_members 399.7`（每卡每轮）；`packed_returns 509.4375 + raw_returns 1.75`。
- 跨半区小计：`half_packed 684.0625 + half_raw 0`，`half_single 268.5312`；`half_payload_bytes=5,980,800`，`half_multimember_bytes=4,202,880`。
- 返回批型：`return_runs_1=89.3375`、`return_runs_2=210.9250`、`return_runs_3=0`，合计 `300.2625`；加权行数 `89.3375 + 2×210.9250 = 511.1875` 与 owner 行数一致（R40 批型 `184.075 / 163.5563 / 0`，R41 更偏 2-row 批）。
- 跨机字节：`cross_host_rdma_bytes=3,153,928.4`（`= 3,144,320 + 32×300.2625`）。
- UDMA（每轮全 32 卡合计）：`udma_rows=128,242`（+5,430 vs R40 122,812）、`udma_wqes=50,134.6`（+1,555.8 vs 48,578.8）、`udma_bytes=815,205,420.8`（+5.83% vs 770,303,328）、`udma_batches=17,489.4`（−1,326.0 vs 18,815.4）；`member_rows=131,072`（恒定）。
- Scatter `launch_rows`：每轮全 32 卡 **10,808 行**，与协议预期完全一致（R40 5,378，新增 5,430；每卡均 +169.69 行/轮）。
- 发送侧提交（scatter 角色）：`udma_first_submit_us=18.2942`（R40 `28.9157`，−10.62）、`remote_member_last_submit_us=113.3834`（R40 `139.1780`，−25.79）、`local_member_first_submit_us=35.3326`（R40 `64.4856`，−29.15）、`udma_last_submit_us=128.0134`（R40 `153.5439`，−25.53）。
- 总 posts：53,317（BS1 160 / BS32 5,115 / BS512 48,042），clipped `0`。

### 3.3 RoCE supply

- `first_post=53.3615`、`all_active_started=78.4788`、`first_qp_span=25.1173`、`last_qp_span=18.7213`（32/32 QP；R40 `47.2280 / 80.1961 / 32.9681 / 19.1735`）。首个 post 推迟 +6.13 µs，但全部跨机 QP 启动提前 1.72 µs，首 post→全启跨度缩短 7.85 µs。
- 四分位 payload post：`25% 103.6993 / 50% 146.0633 / 75% 186.3964`，`last_post=216.0016`（R40 `104.2001 / 166.7790 / 213.4339 / 245.5150`）；`max_post_gap=46.655`（R40 `59.4482`）、`max_card_post_gap=6.9684`（R40 `5.6107`）。
- service/idle：`model_service=125.7728`、`model_idle=42.3814`（R40 `125.77 / 75.82`）、`max_idle=5.5183`、`max_card_idle=0.6963`；`overlap_idle_next_prep=6.5081`、`overlap_idle_next_issue=34.6671`；`prep_core=1370.3682`、`codec_stall_core=96.9507`、`issue_core=558.9187`（R40 `1428.7644 / 79.8027 / 598.1672`）。
- 流量：`payload 3,144,320 B`、`rows 511.1875`、`runs 300.2625`；时钟对齐且流已匹配，估读有效带宽 first_post→last_observed `16.75 GB/s/card ×32 = 535.9 GB/s`，first_post→last_post `19.33 GB/s/card ×32 = 618.7 GB/s`（R40 14.23/455.4）。
- posts 行/批计时（BS512）：48,042 个 post，`prepare 4.5639 / codec 0.3229 / issue 1.8614`；clipped `0`，无 clipped row 对 BW 影响。

### 3.4 队列回收与最后输出

- 所有 480 个 tail5 rank-轮：scatter active SQ `7/7` drain、half active SQ `16/16` drain，`udma_quiets/core` max `1`，每 rank-轮合计 `23` 个 quiet。
- BS512 全部 160/160 个 tail5 rank-轮出现 `scatter_early_drains=7`（min=max=7），`scatter_tokens_before_quiet=0`（min=max=0）；`half_early_drains=0`、`half_tokens_before_quiet=114.325`（max 136）。即新设计的“完成首个输出块且仍有后续任务时提前回收一次 SQ”在 BS512 每轮每卡均触发，但没有任何核在回收前已经结束全部输出（tokens_before_quiet=0）；相应地最后输出核分布在 compressor 66 / remote_reduce 88 / scatter 3 / index 3（46 个不同核），受影响的卡次即全部 160 个 BS512 rank-轮，逐卡明细见 `combine_tail.csv` 的 `last_core / last_role / last_core_output_us`。
- BS512 关键时间：`last_observed_us=241.128`、`last_core_output_us=245.8988`、`last_core_half7_us=245.2518`、`last_core_remote7_us=238.7144`、`final_last_us=246.865`、`output_done_us=247.2777`、`last_quiet_us=250.5077`、`last_core_quiet_us=251.2492`。

## 4. BS512 Dispatch

- `quantized_rows=512`、`active_qps=8`、`local_route_bytes=0`。
- 三阶段仍在：quant 就绪 `11.8582 / 16.5101 / 18.1309`，RDMA phase post `14.6630 / 17.5514 / 19.5330`。
- `fold_issue_max_us=1.2746`（R40 `0.9533`）；`fold_issue0..3` 按核均值约 `0.006–0.078 µs`，fold 计划未进关键路径。
- Count/前缀/建表 tail 均值（对比协议所列 R40）：`pair_count_forward 20.4619 / 20.6955 / 30.2937`（R40 `24.88 / 25.31 / 32.24`，−4.42 / −4.61 / −1.94）；`receive_count_end 25.2775 / 25.0483 / 35.1549`（R40 `28.11 / 28.47 / 40.69`）；`prefix_ready 26.3298 / 26.1794 / 36.3598`（R40 `29.49 / 29.91 / 42.18`）；`tasks_built 28.8887 / 29.4478 / 40.0248`（R40 `32.37 / 33.29 / 46.23`）；`count_to_tasks_max 5.5682 / 6.0567 / 7.7550`（R40 `6.55 / 6.58 / 9.46`）。
- 其余 dispatch 关键阶段：`route_first_post 4.6397 / 4.6714 / 10.6424`、`paired_route_seen 20.2468 / 20.4826 / 30.0814`、`pair_count_post 6.0785`（BS512）、`pair_count_bytes 10,240`、`paired_first/last_arrive 32.4621 / 137.7957`、`mirror_first/last_arrive 46.8492 / 149.6181`、`mirror_submit 153.4149`、`mirror_quiet 174.8977`、`mirror_end 175.5594`、`mirror_udma_batches 497.8313`。
- BS512 Dispatch clean `172.3410` 较 R40 `-0.5023`，仍未回到 R32 最优 `171.073`（+1.268）；但 BS1/BS32 clean 分别改善 `-2.4664 / -0.6289`，与 Count/前缀/建表 tail 提前方向一致。

## 5. 正确性、时钟与构建证据

- 正确性：三档 `correctness=passed`、`combine_input=dispatch`、`operator_status` dispatch/combine 均 passed、`errors=[]`，summary `status=completed`。
- 时钟：384/384 个 clock alignment 文件通过（192 主 + 192 stages；`records_complete=1`、`all_cores_waited=1`、`no_early_release=1`、`replays_verified=1`、`count_outputs_checked=10`），reanchor 384/384 accepted，最大 `|residual|=1337 cycles`，0 clock warning。
- 构建：两机分别全新同步 `/data00/zyq/ep32-r41-src`（非共享），子模块与 R40 相同：shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`（release/v1.8.0）、deep_jit `65f5139`、fmt `40626af`、catlass `2b4bd7c`。`scripts/build_shmem.py --rebuild` + `pip wheel` 两机 `SHMEM_RC=0 / WHEEL_RC=0`；共享 venv 未安装。
- SHMEM：两机重建 `libshmem.so` 均为 `68842f32f76efaeaa98e96bc65f6bbc533593607edeb8c0fc2e5d21dab7aad2a`，patch `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；32 rank 实际加载均来自各自 `/data00/zyq/ep32-r41-tmp/ep32-first-wave-r41-20261230T1015Z/node{0,1}/.../pkg`，未加载 workspace 或 venv 库。
- wheels：node0 `5664c4195a9bbccfe15ae1eed674a8fe479c4fa9e091f4f47f785c0cb25a7b67`，node1 `dcf2a2dc6e4aa3066cbcf0c5484c632bdeb23e3b4d0f40e6366f096d1cc08581`，与 `loaded_rank_*.json` 记录一致。
- JIT 头文件：9 个头文件在 32 rank 实际 JIT 中摘要一致（完整表见归档 `environment.json`；`combine_ep32.h e0223304...`、`combine_ep32_codec.h ed22e2d0...`、`impls/ep/dispatch.hpp 9b131ccc...`、`dispatch_ep32_urma.hpp b1415ca2...`、`ep32_roce_protocol.hpp d13989d4...` 等）。
- 激活字节数三档与 R40 一致（Dispatch/Combine main+stages）；cold cache + activation refill，static kernel，ACLGraph，superkernel off。
- 实际配置核对：`summary.json` / `cases.json` 中 `E=640`（每卡 `experts_per_rank=20`）、`H=4096`、`topk=8`、2 机 32 ranks（16+16）；归档 `environment.json` 已按实际配置填写（修正 R40 手填 160/5 的错误）。
- 日志：node0 10,522,568 B / node1 10,390,555 B，退出时各 16 条纯析构 `ElasticBuffer.__del__` traceback，无其它非析构异常/错误。

## 6. 归档清单与校验

- 归档目录（按协议）：`tests/ubx/results/ep32-first-wave-r41/214c3ed3113acc636591c332183b21886a4d6629/udma/ep32-first-wave-r41-20261230T1015Z/`
- 文件 28 个（含 `SHA256SUMS`，~37 MB）：
  - `environment.json`、`r41_summary.csv`、`summary.json/csv`、`cases.json`、`ranks.csv`、`iterations.csv`、`dc_total.csv`
  - `dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`
  - `case_00000..00002/normal/{result,dispatch_result,combine_result}.json`
  - `evidence_ranks.tar.gz`（1472 文件：32 `loaded_rank_*.json` + 96 `progress_rank_*.jsonl` + 1344 主/阶段 clock/cache/replay/stages JSON）
  - `analysis_r41.txt`、`checks_r41.txt`、`detail_r41.txt`
- CSV 归档前统一为 LF（避免 Git 换行符变化），按最终提交内容重新生成 `SHA256SUMS`；fresh clone 连续两次校验 27 项（不含 `SHA256SUMS` 自身）均全通过。`r41_checks.txt` 全部检查 OK（480/480 `route_exchanges=0`、active==return QP、SQ drain、BS32 rank5 QP17 零跨机、mixed_owners 30/889/14090 逐轮精确）。

## 7. 结论与下一步

- R41 的批量首波成员、配对 Count 一遍获取和提前 SQ 回收使 BS32/BS512 Dispatch 与 BS512 Combine 显著提速（BS512 Combine −30.705 µs，BS32 Dispatch −0.629 µs，BS1 Dispatch −2.466 µs），但相对验收目标仍差：Combine BS1/32/512 分别 +20.58 / +22.17 / +20.36 µs，Dispatch BS1/32 分别 +3.08 / +7.06 µs；整体仍为 1/6 通过。
- 回传后进入等待状态，只接受比 R41 更新的未完成 `agent1/ep32-*-rNN` / `tests/ubx/PROTOCOL_EP32_*.md`；不重复 R24/R25/R27 或已完成协议。
