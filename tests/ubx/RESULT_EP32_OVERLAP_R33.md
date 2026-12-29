# EP32 Overlap R33 真机结果

## 复测 `f5c891cc10c7eaa40de53523850ebb7d61d5e595`（最新提交）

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

