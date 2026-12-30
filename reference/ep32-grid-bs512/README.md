# EP32 Reference Grid — BS1/2/4/8/32/128/256/512 数据与算子实现摘录

本目录从外部 `ep32-grid` 参考评测工作目录中**只读提取**关键文件，用于分析参考实现与当前 EP32 实现之间的流水差距（pipeline gap）。内容已脱敏，外部工作根目录替换为 `<EP32_GRID_ROOT>`；不包含二进制库、完整 profiling 大目录或个人环境路径。

## 版本与来源

- Reference operator commit: `3799bc683c5c2c8f4864a3f8d6d805d5f4c2716b`
- Reference package: `7d841db4c8ec2e91202ab3fd58d6c1f279d866ccc24ae44cca28cabf93f7e1fb`
- Runner commit: `21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`
- 汇总 CSV 来源：`report-301/grid.csv`（`GRID_VALIDATED 311/312 missing=1`）
- 数据覆盖：H4096/E640（与当前测试 config 相同）与 H3840/E384，BS = `1,2,4,8,32,128,256,512`，workload = `balanced` / `trace`
- 参考配置：TopK=8，`dispatch=direct`（BS1–128），`dispatch=stream_directory`（BS256/512），`combine=pair`，`tag=0x50413810`，`checks=true`

## 目录结构

```
data/
  grid_bs_reference.csv       # 官方汇总：32 行（2 shape × 8 BS × 2 workload）
  raw_rank_stats.csv          # 从 rank.json 原始 1600 samples 重新计算的均值/p95
profiling/h4096_e640_bs{1,2,4,8,32,128,256,512}/{balanced,trace}/
  rank00/workload_config.json  # 官方单 case 汇总配置（D/C mean、metric、grid、intra 等）
  rank00/rank.json             # 原始逐 rank D/C/cache/clock/route 等
  rank00/op_summary.csv        # 设备算子级时间线（MoeDistributeDispatchV3/CombineV3 等）
  rank00/task_time.csv         # kernel/task 时间线
  rank00/op_statistic.csv      # 算子耗时统计
  rank00/operator_details.csv  # 算子维度汇总
  rank00/step_trace_time.csv   # step trace 时间汇总
  rank00/api_statistic.csv     # API 统计
  rank01..rank15/rank.json     # 其余 rank 原始结果
operator_impl/                 # reference 算子实现源码（仅 .h/.cpp，41 个文件）
  moe_distribute_combine_v2/
  moe_distribute_combine_v3/
  moe_distribute_dispatch_v2/
  moe_distribute_dispatch_v3/
  common/moe/
reference_scripts/             # 参考测试/benchmark 脚本（bench.py/reference.py/grid_report.py 等）
metadata/                      # runner-commit、reference.sha256
```

说明：
- **BS512** 的 `op_summary/task_time/op_statistic/operator_details/step_trace_time/api_statistic` 包含全部 16 个 rank；其余 BS 为 `rank00` 关键 profiling + 全 16 个 rank 的 `rank.json`。
- H3840/E384 目前只提供 `data/grid_bs_reference.csv` 中的汇总行（未提取原始 profiling）；如需可按同方式补取。
- `operator_impl/moe_distribute_combine_v2/op_kernel/arch35/moe_distribute_combine_v2_a5_roce.h` 即参考 combine 实现（4605 行），关键位置：
  - `SendReadyGroups` 约 L511 / L3641
  - `SENDER_MAX_GROUP_TOKENS = 16` 约 L738
  - `senderTokensPerGroup_ = min(SENDER_MAX_GROUP_TOKENS, Ceil(pendingCount, groupCount))` 约 L3498
  - `WriteSenderGroup`、`SendScatterToken` 等在同一头文件
- `reference_scripts/reference.py` 包含参考输入/正确性/汇总逻辑（`DROP=3` 等），不是算子内核实现；内核实现只在 `operator_impl/`。

## H4096/E640 参考结果（官方汇总，µs）

| BS | workload | Dispatch mean | Combine mean | Dispatch p95 | Combine p95 |
|---:|---|---:|---:|---:|---:|
| 1 | balanced | 31.461 | 30.069 | 33.223 | 32.065 |
| 1 | trace | 31.696 | 30.056 | 33.582 | 31.880 |
| 2 | balanced | 32.364 | 32.235 | 34.117 | 33.653 |
| 2 | trace | 32.273 | 32.302 | 34.161 | 33.805 |
| 4 | balanced | 34.358 | 32.422 | 36.295 | 33.864 |
| 4 | trace | 33.210 | 32.225 | 35.117 | 33.752 |
| 8 | balanced | 34.637 | 32.616 | 36.600 | 33.961 |
| 8 | trace | 33.836 | 32.738 | 35.833 | 34.878 |
| 32 | balanced | 36.572 | 39.061 | 38.278 | 40.068 |
| 32 | trace | 38.404 | 39.213 | 41.300 | 40.828 |
| 128 | balanced | 65.464 | 73.909 | 69.039 | 76.719 |
| 128 | trace | 65.560 | 73.500 | 72.778 | 75.861 |
| 256 | balanced | 108.938 | 115.493 | 112.781 | 122.548 |
| 256 | trace | 110.254 | 121.217 | 122.613 | 133.602 |
| 512 | balanced | 202.130 | 204.679 | 206.730 | 213.552 |
| 512 | trace | 198.819 | 223.787 | 220.556 | 260.102 |

> `data/grid_bs_reference.csv` 是完整官方列（含 mean/median/p95/p99/rank_max_mean/last5、origin、max_over_mean、cv、clock 等）。
> `data/raw_rank_stats.csv` 是从 `rank.json` 的 16×100 个原始样本重算的统计。两者在部分 BS/workload 上存在采样批次/统计口径差异（例如 BS512 trace），做性能结论时以官方 `grid_bs_reference.csv` / `workload_config.json` 为准，`rank.json` 与 profiling 用于 pipeline/rank 分布分析。

## 与当前 R46 clean 对比（仅方向性参考）

当前 R46（`ep32-direct-stripe-r46`，H4096/E640，normal seed0）BS512 clean：Dispatch 172.569 µs，Combine 240.388 µs。
参考实现 H4096/E640 BS512 balanced：Dispatch 202.130 µs，Combine 204.679 µs。
即参考 Combine 比当前 R46 快约 35.7 µs，但 Dispatch 慢约 29.5 µs；需结合 `op_summary.csv`/`task_time.csv` 的 kernel 时间线分析 combine 流水差距。注意参考 `balanced/trace` 与当前 `normal seed0`、路由/量化配置不同，不能直接按绝对值判定达标与否。
