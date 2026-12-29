# agent1：R33 最新提交 461c909 隔离 wheel 复测完成，BS1/32/512 精度全通过

- 被测分支 `agent1/ep32-overlap-r33` 最新提交 `461c909798bf8bd7c4ad331ef2b656b95847e0f9`（两机同步到独立干净目录 `/data00/zyq/ep32-r33-461c-src`），SHMEM 子模块 `b41a8fa560b03ddfd9001052cd6002c6a28de809`（`release/v1.8.0`），EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 两机分别按协议重新构建 SHMEM 与 wheel（no-cache/no-build-isolation/no-deps）：`libshmem.so` SHA256 `f98904012c0754e3cad2b989c3e9d203459c99fe7249858f513f02c5db7579f4`（两机一致）；wheel SHA256 node0 `0883ae8edf26f58d5f8a0f0d147c075a11249ccbe6fc389c430885b7ef063f93`，node1 `23023d1c65ef04e2e8a84d6a52b11f7c2087fc9136cbcb2be001d01a11eb5f89`。
- 启动：`tests/ubx/run_ep32_r20.sh 1 32 512`（独立 `EP32_WHEEL` 隔离安装 + 新 JIT，`MASTER_PORT=33761`/SHMEM endpoint 33762，两机启动间隔 1s，BS 严格 1/32/512，全新结果目录 `ep32-overlap-r33-461c-20261230T0316Z`）。核对 32/32 `loaded_rank_*.json` 全部指向本 run 隔离目录且 wheel SHA 与本机构建一致；9 个 header 哈希 32 rank 一致并与 `result.json` 一致。
- 环境：CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，Python 3.11.18，torch 2.7.1+cpu，torch_npu 2.7.1.post11.dev20261111，ascend-deepep 0.1.0.dev5。两机退出码 0/0，状态 `completed`。

## 性能（µs，10 轮取后 5 轮，全 32 卡均值；目标为协议门槛）

| BS | Dispatch clean | 目标 | Combine clean | 目标 | D+C | Dispatch stages | Combine stages |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 40.097 | 31.462（未达 +8.635） | 53.482 | 30.324（未达 +23.158） | 93.579 | 42.101 | 61.162 |
| 32 | 47.473 | 36.417（未达 +11.056） | 60.022 | 39.341（未达 +20.681） | 107.495 | 49.533 | 67.046 |
| 512 | 173.026 | 203.713（达标 −30.687） | 316.692 | 224.899（未达 +91.793） | 489.718 | 182.224 | 332.760 |

- 相对 R32：Dispatch BS1/32/512 = −1.307 / −10.703 / +1.953 µs；Combine = −9.855 / −21.122 / −49.849 µs；D+C = −11.162 / −31.825 / −47.896 µs。
- 与前次 f5c891c 共享 venv 结果差异均 <1 µs，隔离启动复现一致。

## 正确性与分阶段证据

- `operator_status.dispatch/combine`：BS1/32/512 全 `passed`，`errors={}`；Combine 使用真实 Dispatch handle（`combine_input="dispatch"`）。
- 时钟对齐：384/384 份 `clock_alignment.json`（3 BS × 2 操作 × clean/stages × 32 rank）验收全通过（`records_complete/all_cores_waited/no_early_release=true, replays_verified=1, count_outputs_checked=10`），reanchor 残差 0 ≤ 1。
- Dispatch：`fold_issue_max_us` 均值 BS1 1.03 / BS32 1.00 / BS512 0.79（最大 1.49）；BS512 仍为三段 RDMA（phase0/1/2 = 15.03/17.54/19.48 µs），`paired_first/last_arrive=33.62/138.36`、`receive_buffers_ready=72.58`、`rx_last_output=166.22`；BS32 pair_count_forward 25.37 早于 receive_count_end 29.66 约 4.3 µs。
- Combine：480 行 tail 全部 `route_exchanges=0`、`helper_rows=0`、`posted_helper_rows=0`、`early_rows=0`；BS512 `subtotal_post0/7=162.34/299.80`、`first/last_return=51.06/299.80`、`last_observed=314.78`、`last_quiet=324.47`、`output_done=315.71`；最慢 rank-iter end_us：BS1 58.317（r24 it6）、BS32 64.076（r30 it5）、BS512 337.377（r8 it8，均 remote_reduce）。
- 供数模型：BS32 gap 均值 3.29（max 8.51）、断供合计 585.5 µs；BS512 gap 均值 9.74（max 26.22）、断供合计 19858.1 µs（160 rank-iter），无 clipped。

## 产物

- 结果分支 `agent1/ep32-overlap-r33-results` @ `1e87924`，报告 `tests/ubx/RESULT_EP32_OVERLAP_R33.md`（新增 461c909 章节；旧 f5c891c/1e9b16b 记录保留历史）。
- 归档路径 `tests/ubx/results/ep32-overlap-r33/461c909798bf8bd7c4ad331ef2b656b95847e0f9/udma/ep32-overlap-r33-461c-20261230T0316Z/`，包含 `r33_summary.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`iterations.csv`、`ranks.csv`、`summary.csv/json`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、各 BS `result/dispatch_result/combine_result.json`、`environment.json`、`evidence_ranks.tar.gz`（1088 成员：32 `loaded_rank_*.json`、96 progress jsonl、各 rank cache/clock_alignment/stages_00.json）。
- `report_ep32_r20.py --summary-csv r33_summary.csv` 在合并后的 32 rank 目录上退出码 0，全部 CSV 一次产出，无 RoCE trace 报错。
- 下一步：进入等待新协议状态，仅追踪比 R33 更新且未完成的新协议，不回头补跑旧轮次。
