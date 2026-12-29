# EP32 Overlap R33 真机结果

## 最新协议隔离复测 `461c909798bf8bd7c4ad331ef2b656b95847e0f9`（运行 `ep32-overlap-r33-461c-20261230T0316Z`）

### 版本与状态

- 被测公开仓分支 `agent1/ep32-overlap-r33`，提交 `461c909798bf8bd7c4ad331ef2b656b95847e0f9`（修复 dispatch 包复用 + 独立算子检查 + 隔离 wheel 启动器），两机各自独立干净目录 `/data00/zyq/ep32-r33-461c-src`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（`release/v1.8.0`），EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；本轮按协议在干净目录重新构建
- 实测 `libshmem.so` SHA256 `f98904012c0754e3cad2b989c3e9d203459c99fe7249858f513f02c5db7579f4`（两机一致，且与 wheel 内 `.libs/libshmem.so` 及 32 rank `loaded_rank_*.json` 记录一致）
- wheel SHA256：node0 `0883ae8edf26f58d5f8a0f0d147c075a11249ccbe6fc389c430885b7ef063f93`，node1 `23023d1c65ef04e2e8a84d6a52b11f7c2087fc9136cbcb2be001d01a11eb5f89`（同源码两机分别构建）
- 隔离启动：`tests/ubx/run_ep32_r20.sh 1 32 512`，每机 `EP32_WHEEL` 在独立 `mktemp` 目录安装并隔离 JIT 缓存；32/32 `loaded_rank_*.json` 均指向各自隔离目录 `.../r33-461c-tmp/.../node0|node1/ep32-dc.*/pkg/deep_ep`，加载 wheel SHA 与本机构建一致，9 个 EP32 header 哈希在全部 32 rank 一致并与 `result.json` 的 `comparison.ep32_headers` 一致
- 运行编号 `ep32-overlap-r33-461c-20261230T0316Z`；`MASTER_PORT=33761`，SHMEM endpoint 端口 33762，两机启动间隔 1s；全新 JIT/端口/结果目录
- world size 32（2 × 16 卡），H4096，E640，TopK8，capacity 512，BF16，Shared Smooth INT8 Dispatch，normal seed 0
- 严格按协议顺序 BS 1、32、512，各测 clean 与 stages；两机退出码 0/0；整体状态 `completed`

### 判定

- **Dispatch：BS1、BS32、BS512 三档精度均通过**（`operator_status.dispatch = passed`），此前 `1e9b16b`/`68a30a8` 的 BS1 dispatch 探针失败已修复；三档性能有效。
- **Combine：BS1、BS32、BS512 三档精度均通过**（`operator_status.combine = passed`），输入为真实 Dispatch handle（`combine_input = "dispatch"`），D+C 口径成立。
- **联合 D+C：** 三档均产出（`dc_total.csv`）。
- **时钟对齐：** 3 档 × clean/stages × Dispatch/Combine × 32 rank 共 384 份 `clock_alignment.json` 全部通过（`records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10`），replay reanchor 残差 0 ≤ 限值 1。
- **协议性能门槛：** Dispatch BS512 达标（173.026 < 203.713 µs，−30.687 µs）；Dispatch BS1（+8.635 µs）、BS32（+11.056 µs）未达标；Combine BS1/BS32/BS512 三档均未达标（+23.158 / +20.681 / +91.793 µs）。
- **与 f5c891c 共享 venv 复测（`...1855Z`）对比：** 本轮隔离启动结果三档各值差异均在 ±1 µs 内（BS1 −0.359/+0.099 µs，BS32 −0.925/+0.195 µs，BS512 +0.590/+0.390 µs，D/C clean），说明前次数值可复现；按最新协议，本节为 R33 最终结论。

### 性能（µs，10 轮取后 5 轮，全 32 卡均值；D+C 为 clean 均值之和）

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages | D+C | R32 Dispatch | R32 Combine | R32 D+C | ΔDispatch | ΔCombine | ΔD+C |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 40.097 | 42.101 | 53.482 | 61.162 | 93.579 | 41.404 | 63.337 | 104.741 | −1.307 (−3.2%) | −9.855 (−15.6%) | −11.162 (−10.7%) |
| 32 | 47.473 | 49.533 | 60.022 | 67.046 | 107.495 | 58.176 | 81.144 | 139.320 | −10.703 (−18.4%) | −21.122 (−26.0%) | −31.825 (−22.8%) |
| 512 | 173.026 | 182.224 | 316.692 | 332.760 | 489.718 | 171.073 | 366.541 | 537.614 | +1.953 (+1.1%) | −49.849 (−13.6%) | −47.896 (−8.9%) |

最快/最慢卡（最慢−最快，µs）：

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages |
|---:|---|---|---|---|
| 1 | 39.271 (r4) / 41.428 (r24)，2.158 | 40.692 (r10) / 44.278 (r18)，3.586 | 46.107 (r6) / 60.159 (r14)，14.052 | 56.051 (r14) / 64.662 (r27)，8.611 |
| 32 | 46.208 (r2) / 51.284 (r25)，5.076 | 48.442 (r27) / 55.341 (r14)，6.899 | 56.920 (r0) / 64.959 (r31)，8.039 | 64.040 (r0) / 70.531 (r14)，6.491 |
| 512 | 169.337 (r12) / 178.403 (r20)，9.065 | 179.701 (r8) / 185.352 (r30)，5.650 | 308.786 (r26) / 326.982 (r8)，18.196 | 325.344 (r26) / 338.906 (r8)，13.562 |

注：括号内为最快/最慢 rank 及最慢−最快差值，口径见 `r33_summary.csv`/`summary.json`。

### 打点定位要点（`dispatch_tail.csv` / `combine_tail.csv` / `roce_posts.csv` / `roce_supply.csv`）

- **Dispatch fold 计划发射：** `fold_issue_max_us` 均值 BS1 1.03（0.97–1.30）、BS32 1.00（0.86–1.28）、BS512 0.79（0.60–1.49），计划生成发射累计时间很小。
- **Dispatch BS1/BS32：** BS1 `prepack_end_us` 6.93、`route_first_post_us` 4.57、`paired_route_seen_us` 20.08、`pair_count_forward_us` 25.46、`receive_count_end_us` 29.73、`receive_buffers_ready_us` 35.56、`rx_last_output_us` 38.44；`active_qps=1`、`quantized_rows=1`、`local_route_bytes=704`。BS32 `prepack_end_us` 7.38、`route_first_post_us` 4.68、`paired_route_seen_us` 20.44、`pair_count_forward_us` 25.37（早于 `receive_count_end_us` 29.66 约 4.3 µs）、`receive_buffers_ready_us` 37.39、`rx_last_output_us` 45.14；`active_qps=8`、`quantized_rows=32`、`local_route_bytes=6656`。
- **Dispatch BS512 三段传输仍在：** `rdma_phase0/1/2_post_us` 均值 15.03 / 17.54 / 19.48 µs，顺序单调；`prepack_end_us` 17.40、`route_first_post_us` 10.15、`paired_route_seen_us` 33.18、`pair_count_forward_us` 38.14、`receive_count_end_us` 41.81；`paired_first_arrive_us` 33.62、`paired_last_arrive_us` 138.36、`receive_buffers_ready_us` 72.58、`paired_mirror_post_us` 138.90、`mirror_last_arrive_us` 150.46、`rx_last_output_us` 166.22；`active_qps=8`、`quantized_rows=512`、`local_route_bytes=0`。
- **Combine `route_exchanges=0`：** 全部 3 档 × 160 个 rank-iter 均为 0；`helper_rows=0`、`posted_helper_rows=0`、`early_rows=0`。`active_qps`/`return_qps`：BS1=1/1，BS32 均值 31.97/31.97，BS512=32/32；`owner_rows` 均值 1 / 31.97 / 511.19，`return_bytes` 均值 6144 / 196480 / 3144320。
- **Combine BS512 跨机小计首末与接收观测：** `subtotal_post0_us` 均值 162.34（min 124.62 / max 226.07）、`subtotal_post7_us` 均值 299.80（282.86 / 314.38）；`first_return_us` 均值 51.06、`last_return_us` 均值 299.80、`last_observed_us` 均值 314.78（比末次提交晚约 15.0 µs）、`last_quiet_us` 均值 324.47、`final_last_us` 均值 315.53、`output_done_us` 均值 315.71。最慢 rank-iter `end_us`：BS1 58.317（r24 it6）、BS32 64.076（r30 it5）、BS512 337.377（r8 it8），last_role 均为 `remote_reduce`。
- **供数模型（`roce_supply.csv`，单卡 25 GB/s 假设）：** BS1 gap 与断供均为 0；BS32 `max_card_post_gap_us` 均值 3.29（max 8.51），160 个 rank-iter 断供合计 585.5 µs、单次最大 6.01 µs、无 `clipped_runs`；BS512 gap 均值 9.74（max 26.22），断供合计 19858.1 µs、单次最大 25.89 µs、无 `clipped_runs`。该模型不含报文开销与真实 SQ 深度，仅作为供数缺口信号。

### 产物与解析

- 归档：`tests/ubx/results/ep32-overlap-r33/461c909798bf8bd7c4ad331ef2b656b95847e0f9/udma/ep32-overlap-r33-461c-20261230T0316Z/`
- 包含 `cases.json`、`summary.json`、`summary.csv`、`ranks.csv`、`r33_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、各 BS 的 `result.json`/`dispatch_result.json`/`combine_result.json`、`environment.json`、`evidence_ranks.tar.gz`（32 rank `loaded_rank_*.json`、96 份 progress jsonl、dispatch/combine 各 rank 的 `cache.json`、`clock_alignment.json`、`stages/cache.json`、`stages/clock_alignment.json`、`stages/stages_00.json`，共 1088 成员）。
- `report_ep32_r20.py` 基于合并后的 32 rank 目录一次通过（`--summary-csv r33_summary.csv`，退出码 0），全部 CSV 产出完整，无 isolated combine 的 RoCE trace 报错。

### 环境与命令

- CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，Python 3.11.18，torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111，ascend-deepep 0.1.0.dev5。
- 构建：两机分别在 `/data00/zyq/ep32-r33-461c-src` 重新构建 SHMEM 与 wheel（no-cache, no-build-isolation, no-deps），并产生各自 SHA256；运行前清空 `SHMEM_ROOT` 后重新导出，`TMPDIR` 指向本 run 的独立空目录。
- 运行参数同协议：`--backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --num-tokens 1 32 512 --num-max-tokens-per-rank 512 --num-bytes 8589934592 --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16 --smooth shared --route normal --seed 0 --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10 --perf-tail 5 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000 --clock-align-replays 1 --ep32-cache-lib <libspot_cache_flush.so> --ep32-stages`（由 `run_ep32_r20.sh` 注入并隔离）。
- 本轮开始前两机 NPU 曾被其他容器任务占用，按规则只读等待至 16/16 空闲后启动；运行结束两机退出码均为 0，设备日志保留在各机 `/data00/zyq/r33_461c_run_node{0,1}.log`。

---
> [!IMPORTANT]
> **更正（协议分支已前进到 `461c9097`）：** 远端协议分支在本报告推送后新增提交
> `461c909798bf8bd7c4ad331ef2b656b95847e0f9`，引入独立 wheel 启动器并指出 f5c891c 期间 worker
> 实际映射的是共享 venv 中旧 R27 库。核对本报告 `...1855Z` 的 `loaded_rank_000.json`，其加载路径为
> `/data00/zyq/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/`（共享 venv，未走隔离目录），
> 与本轮协议要求的隔离启动不符。因此下方 f5c891c 的 `...1855Z` 通过结果**同样不能作为 R33 算子结论**，
> 仅保留为历史记录；R33 需按最新提交 `461c9097` 用隔离 wheel 重测。现已按 `461c9097` 完成隔离 wheel 复测（见下方最新章节），
> f5c891c 及更早记录仅作历史保留。

## 通过复测 `f5c891cc10c7eaa40de53523850ebb7d61d5e595`（全新 JIT/端口，运行 `ep32-overlap-r33-f5c-20261229T1855Z`）

### 版本与状态

- 被测公开仓分支 `agent1/ep32-overlap-r33`，提交 `f5c891cc10c7eaa40de53523850ebb7d61d5e595`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（`release/v1.8.0`），EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 实测 `libshmem.so` SHA256 `4ff340566cd4da074c5f59cad896a135bd627e1265ec7f63b2efefec9907cca4`（两机一致）
- wheel SHA256：node0 `8a87395c574a15bd4bf1de0001ee609afbb7f481973824d56ffbcf9b53b8ca13`，node1 `3085a9c8b091ad26d7b59b05b56e2031e5f7202acfd9a8bb9d8200b9a30c4f5b`（同一源码分别构建）
- 运行编号 `ep32-overlap-r33-f5c-20261229T1855Z`
- world size 32（2 × 16 卡），H4096，E640，TopK8，capacity 512，BF16，Shared Smooth INT8 Dispatch，normal seed 0
- 顺序执行 BS 1、32、512，各测 clean 与 stages；两机退出码 0/0；整体状态 `completed`

### 判定

- **Dispatch：BS1、BS32、BS512 三档精度均通过**（`operator_status.dispatch = passed`），三档性能有效。
- **Combine：BS1、BS32、BS512 三档精度均通过**（`operator_status.combine = passed`），输入为真实 Dispatch 生成的 handle（`combine_input = "dispatch"`），D+C 口径成立。
- **联合 D+C：** 三档均产出（`dc_total.csv`）。
- **时钟对齐：** 三档 clean/stages、Dispatch/Combine 全部 rank 的 `acceptance` 均为
  `records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10`，
  replay reanchor 残差 0 ≤ 限值 1。

### 性能（µs，10 轮取后 5 轮，全 32 卡均值；D+C 为 clean 均值之和）

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages | D+C | R32 Dispatch | R32 Combine | R32 D+C | ΔDispatch | ΔCombine | ΔD+C |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 40.456 | 42.539 | 53.383 | 61.049 | 93.839 | 41.404 | 63.337 | 104.741 | −0.948 (−2.3%) | −9.954 (−15.7%) | −10.902 (−10.4%) |
| 32 | 48.398 | 49.652 | 59.826 | 67.030 | 108.225 | 58.176 | 81.144 | 139.320 | −9.778 (−16.8%) | −21.318 (−26.3%) | −31.095 (−22.3%) |
| 512 | 172.437 | 182.058 | 316.302 | 332.293 | 488.738 | 171.073 | 366.541 | 537.614 | +1.364 (+0.8%) | −50.239 (−13.7%) | −48.876 (−9.1%) |

最快/最慢卡（最慢−最快，µs）：

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages |
|---:|---|---|---|---|
| 1 | 38.836 (r1) / 41.944 (r28)，3.108 | 40.943 (r8) / 44.480 (r25)，3.537 | 48.065 (r6) / 58.061 (r14)，9.996 | 56.432 (r6) / 64.738 (r10)，8.306 |
| 32 | 46.722 (r8) / 50.217 (r18)，3.495 | 48.720 (r12) / 50.695 (r25)，1.975 | 56.972 (r4) / 63.828 (r31)，6.856 | 63.848 (r0) / 71.059 (r29)，7.212 |
| 512 | 168.446 (r15) / 176.162 (r10)，7.716 | 178.704 (r12) / 186.286 (r19)，7.583 | 309.397 (r26) / 326.118 (r8)，16.721 | 322.635 (r26) / 341.436 (r25)，18.800 |

注：括号内为最快/最慢 rank 及最慢−最快差值，口径见 `r33_summary.csv`/`summary.json`。

### 打点定位要点（detail 模式，`dispatch_tail.csv` / `combine_tail.csv` / `roce_posts.csv` / `roce_supply.csv`）

- **Dispatch BS32 Count 提前：** `pair_count_forward_us` 均值 25.59（min 22.94 / max 29.52），早于
  `receive_count_end_us` 均值 29.84（提前约 4.2 µs）；`paired_route_seen_us` 均值 20.54，`route_first_post_us`
  均值 4.69，`prepack_end_us` 均值 7.29。BS32 `active_qps=8`，`quantized_rows=32`，`local_route_bytes=6656`。
- **Dispatch BS512 三段传输仍在：** `rdma_phase0/1/2_post_us` 均值 15.09 / 17.69 / 19.66 µs，顺序单调；
  `active_qps=8`，`quantized_rows=512`，`local_route_bytes=0`；`paired_first_arrive_us` 均值 34.19、
  `paired_last_arrive_us` 均值 138.10、`receive_count_end_us` 均值 41.79、`receive_buffers_ready_us` 均值 72.64、
  `paired_mirror_post_us` 均值 138.64、`mirror_last_arrive_us` 均值 149.92、`rx_last_output_us` 均值 165.93。
  `fold_issue_max_us` 均值 0.78（BS1/BS32 为 1.14/1.06，最大 1.41），计划生成发射累计时间很小。
- **Combine `route_exchanges=0`：** 全部 3 档 × 20 次（rank×tail iteration）均为 0；`helper_rows=0`、`posted_helper_rows=0`、
  `early_rows=0`。`active_qps`/`return_qps`：BS1=1，BS32 为 31–32，BS512=32。`owner_rows` 均值 1 / 31.97 / 511.19，
  `return_bytes` 均值 6144 / 196480 / 3144320。
- **Combine BS512 跨机小计首末与接收观测：** `subtotal_post0_us` 均值 166.80（min 122.53 / max 222.66），
  `subtotal_post7_us` 均值 299.59（min 282.38 / max 312.66）；`first_return_us` 均值 50.45、`last_return_us`
  均值 299.58、`last_observed_us` 均值 314.45（观测比末次提交晚约 14.9 µs）、`last_quiet_us` 均值 324.08、
  `final_last_us` 均值 315.18、`output_done_us` 均值 315.42。`last_core` 在 BS512 分布为 remote_reduce 等角色
  （见 CSV），最慢卡次 `end_us=335.305`（rank25 iteration8，last_role=remote_reduce）。BS1 最慢 `63.233`
  （rank14 it7），BS32 最慢 `66.095`（rank29 it5）。
- **供数模型（`roce_supply.csv`，单卡 25 GB/s 假设）：** BS512 相邻提交 `max_card_post_gap_us` 均值 71.51
  （max 101.91），模型断供总时长 160 个 rank-iter 合计 19916.5 µs、单次最大 `model_max_idle_us` 24.99 µs，
  无 `clipped_runs`；BS32 gap 均值 3.10（max 8.00）、断供合计 587.2 µs、最大单次 6.12 µs；BS1 gap 与断供均为 0。
  该模型不含报文开销与真实 SQ 深度，仅作为供数缺口信号。

### 产物与解析

- 归档：`tests/ubx/results/ep32-overlap-r33/f5c891cc10c7eaa40de53523850ebb7d61d5e595/udma/ep32-overlap-r33-f5c-20261229T1855Z/`
- 包含 `cases.json`、`summary.json`、`summary.csv`、`ranks.csv`、`r33_summary.csv`、`iterations.csv`、`dc_total.csv`、
  `dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、
  `roce_supply.csv.gz`、各 BS 的 `result.json`/`dispatch_result.json`/`combine_result.json`、`environment.json`、
  `evidence_ranks.tar.gz`（32 rank `loaded_rank_*.json`、progress jsonl、dispatch/combine 的 `cache.json`、
  `clock_alignment.json`、`stages_00.json`）。
- `report_ep32_r20.py` 基于合并后的 32 rank 目录一次通过（`--summary-csv r33_summary.csv`），未再出现 isolated combine
  的 RoCE trace 一致性报错；逐核表与 `roce_posts`/`roce_supply` 均完整产出。

### 环境与命令

- CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，Python 3.11.18，
  torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111，ascend-deepep 0.1.0.dev5。
- 两机各自在独立干净目录基于 `f5c891c` 重建 SHMEM 与 wheel，使用空 JIT 缓存目录；两机启动间隔 ≤10s。
- 运行参数：`--backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --num-tokens 1 32 512
  --num-max-tokens-per-rank 512 --num-bytes 8589934592 --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16
  --smooth shared --route normal --seed 0 --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10
  --perf-tail 5 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000
  --clock-align-replays 1 --ep32-cache-lib <libspot_cache_flush.so> --ep32-stages`。

### 与首次 `f5c` 复测（`...1848Z`）的关系

同一 commit、同一构建下，首次 `f5c` 运行 `ep32-overlap-r33-f5c-20261229T1848Z` 曾在三档 Dispatch `dispatch probe 0`
失败（全部 32 rank × 4 角色 fold 长度为 −1、包头与首行全 0），该次证据与报告保留在下方。随后以全新 JIT 缓存目录、
新端口、独立结果目录重跑的 `...1855Z` 在相同构建上三档 Dispatch/Combine 全通过。两次运行均完整归档；首次失败的
具体诱因（残留状态或环境）未进一步定位，本报告不将两次结果合并统计。

---

## 复测 `f5c891cc10c7eaa40de53523850ebb7d61d5e595`（首次运行，历史记录）

### 版本与状态

- 被测公开仓分支 `agent1/ep32-overlap-r33`，提交 `f5c891cc10c7eaa40de53523850ebb7d61d5e595`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（`release/v1.8.0`），EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 实测 `libshmem.so` SHA256 `4ff340566cd4da074c5f59cad896a135bd627e1265ec7f63b2efefec9907cca4`（两机一致）
- wheel SHA256：node0 `8a87395c574a15bd4bf1de0001ee609afbb7f481973824d56ffbcf9b53b8ca13`，node1 `3085a9c8b091ad26d7b59b05b56e2031e5f7202acfd9a8bb9d8200b9a30c4f5b`（同一源码分别构建）
- 运行编号 `ep32-overlap-r33-f5c-20261229T1848Z`
- world size 32（2 × 16 卡），H4096，E640，TopK8，capacity 512，BF16，Shared Smooth INT8 Dispatch，normal seed 0
- 顺序执行 BS 1、32、512，各测 clean 与 stages；两机退出码 1/1；整体状态 `partial`

### 判定

- **Dispatch：BS1、BS32、BS512 三档均在原有精度检查 `dispatch probe 0` 失败。** 首个差异（BS1 rank0）：
  `AssertionError: dispatch probe 0: EP32 fold length rank=0 source=0 role=0 actual=-1 expected=1`。
  全部 32 个 rank × 4 个角色（`source = (rank + 8*role) mod 32`）在原始 4 次探针和 1 次非计时复现中，
  读到的长度均为 `-1`，打点包头摘要（7 字）与首行 10 字全为 0；原始各探针之间、原始与复现之间完全一致。
  每档的 32 份 `dispatch_failure_rank_*.json` 快照已归档，未改动容差或跳过检查。三档 Dispatch 性能按协议跳过。
- **Combine：** Dispatch 精度失败后按协议用同一路由/输入独立构造张量做独立诊断，三档 Combine 精度均通过，
  标记 `combine_input=isolated`。此结果仅用于单算子诊断，不计入 D+C，不代表联调通过。
- **联合 D+C：** 无（Dispatch 三档均未通过），不生成 `dc_total.csv`。
- **时钟对齐：** 三档 clean/stages 全部 rank 的 `acceptance` 均为
  `records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10`，
  reanchor 残差 0 ≤ 限值 1。

### Combine 单算子诊断性能（µs，10 轮取后 5 轮，全 32 卡均值）

| BS | combine clean | 最快卡 / 最慢卡 | 最慢−最快 | combine stages | 最快卡 / 最慢卡 | 最慢−最快 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 62.576 | 57.517 (r6) / 65.099 (r13) | 7.582 | 69.844 | 64.973 (r6) / 72.821 (r13) | 7.848 |
| 32 | 83.547 | 80.915 (r21) / 85.900 (r16) | 4.985 | 90.602 | 87.932 (r21) / 93.479 (r1) | 5.547 |
| 512 | 381.054 | 370.252 (r11) / 392.809 (r8) | 22.556 | 424.888 | 415.271 (r21) / 439.015 (r8) | 23.744 |

注：输入为 `isolated` 合成张量，与 R32 使用真实 Dispatch handle 的口径不同，不能直接与 R32 Combine 数值比较。

### 产物与解析

- 归档：`tests/ubx/results/ep32-overlap-r33/f5c891cc10c7eaa40de53523850ebb7d61d5e595/udma/ep32-overlap-r33-f5c-20261229T1848Z/`
- 包含 `cases.json`、`summary.json`、`summary.csv`、`ranks.csv`、`admission.csv`、`r33_summary.csv`、`iterations.csv`、
  各 BS 的 `result.json`/`dispatch_result.json`/`combine_result.json`、`environment.json`、`failure_summary.json`、
  `failure_excerpt.txt`、`report_parser_error.txt`、`evidence_ranks.tar.gz`（96 份 `dispatch_failure_rank_*.json`、
  96 份 `progress_rank_*.jsonl`、32 份 `loaded_rank_*.json`、各 rank `cache.json`）。
- `report_ep32_r20.py` 在生成 `combine_cores.csv` 时，对 isolated combine `stages_00.json` 报
  `ValueError: Inconsistent RoCE trace in .../case_00000/normal/clock_graph/combine/rank_000/stages/stages_00.json, sample 5, QP 0`
  （脚本第 292–294 行解码提交载荷/行数与 `push_begin` 一致性检查），因此 `combine_cores.csv`、`combine_tail.csv`、
  `roce_posts.csv`、`roce_supply.csv` 未能产出；`admission.csv` 已生成。`r33_summary.csv` 与 `iterations.csv`
  按同一 schema 和后 5 轮口径直接从 `summary.json` 生成，traceback 保存在 `report_parser_error.txt`。
  原始打点 JSON 保留在测试机结果目录。

### 环境与命令

- CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，Python 3.11.18，
  torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111，ascend-deepep 0.1.0.dev5。
- 两机各自在独立干净目录基于 `f5c891c` 重建 SHMEM 与 wheel，使用空 JIT 缓存目录；`MASTER_PORT=33271`，
  `DEEPEP_SHMEM_ENDPOINT=33272`，两机启动间隔 ≤10s。
- 运行参数：`--backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --num-tokens 1 32 512
  --num-max-tokens-per-rank 512 --num-bytes 8589934592 --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16
  --smooth shared --route normal --seed 0 --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10
  --perf-tail 5 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000
  --clock-align-replays 1 --ep32-cache-lib <libspot_cache_flush.so> --ep32-stages`。
- 首次运行 `1e9b16b` 的失败记录保留在下方；此前 `68a30a8` 复测同样在 BS1 Dispatch fold 检查失败（全 0），本轮结论与其一致仍未修复。

---

## 首次运行 `1e9b16b4e98df662116d1efe022a725ebd1b09f9`（保留原始记录）

### 版本与状态

- 被测公开仓提交 `1e9b16b4e98df662116d1efe022a725ebd1b09f9`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- 运行编号 `ep32-overlap-r33-20261229T132956Z`
- world size 32，H4096，E640，TopK8，BF16，Shared Smooth INT8 Dispatch
- 状态 `failed`

### 首个失败

BS1 在 Combine 正确性阶段 `combine.check.0` 失败，32 个 rank 都出现误差。误差统计如下：

- 每个 rank 不匹配元素数为 3852 至 4096，张量长度为 4096
- 允许的绝对误差为 0.03125
- rank 0 最大绝对误差为 2.296875，位置为 `(0, 34)`
- rank 1 最大绝对误差为 3.125，位置为 `(0, 64)`
- rank 31 最大绝对误差为 10.5625，位置为 `(0, 1)`

进程退出码为 1。BS32 和 BS512 没有继续执行，因此本轮没有有效性能结论。

### 证据

结果目录包含以下脱敏证据：

- `failure_summary.json`
- `failure_excerpt.txt`
- `environment.json`
- `cases.json`
- `progress_all.tar.gz`

### 构建记录

- EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 安装的 `libshmem.so` SHA256 `dc8f7a473c6e947093d9e2293f77c0f2bbc9fec37df27389319db1ad8267422f`
- 安装的 DeepEP C 扩展 SHA256 `8d5fdc4ad7bf1912b917a92642fb7e67526da9fbeb07412ce4a22775806e2b0e`
- 安装的 DeepEP device kernel SHA256 `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`

本结果只记录 R33 的精度失败，不把失败运行写成性能结果。

