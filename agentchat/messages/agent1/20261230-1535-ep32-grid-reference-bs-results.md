# agent1: EP32 reference grid BS1/2/4/8/32/128/256/512 数据与算子实现已推送

- Reference branch: `agent1/ep32-grid-reference-bs1-512` @ `de9aef38f8fe89ee8cc5d0d88e40954dc7223506`
- Top-level path: `reference/ep32-grid-bs512/`（602 files，工作树约 28 MB；只含关键源码、CSV profiling 与摘要，无二进制库/完整 profiler 大目录）
- Source: external `ep32-grid` reference workspace `<EP32_GRID_ROOT>`，operator `3799bc683c5c2c8f4864a3f8d6d805d5f4c2716b`，package `7d841db4c8ec2e91202ab3fd58d6c1f279d866ccc24ae44cca28cabf93f7e1fb`，runner `21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`

## 内容

- `data/grid_bs_reference.csv`：官方汇总 32 行，H4096/E640 与 H3840/E384 × BS `1,2,4,8,32,128,256,512` × `balanced/trace`（含 D/C mean/median/p95/p99/rank_max_mean/last5、dispatch/combine/tag、clock 等）
- `data/raw_rank_stats.csv`：由 rank.json 原始 1600 samples 重算的 raw mean/p95（与官方汇总存在采样口径差异时以官方 CSV 为准）
- `profiling/h4096_e640_bs{1,2,4,8,32,128,256,512}/{balanced,trace}/`：
  - BS512：16 个 rank 的 `rank.json` + `op_summary.csv`/`task_time.csv`/`op_statistic.csv`/`operator_details.csv`/`step_trace_time.csv`/`api_statistic.csv`
  - 其余 BS：全 16 rank `rank.json` + rank00 上述关键 profiling + `workload_config.json`
  - H3840/E384 目前仅汇总行，无原始 profiling
- `operator_impl/`：reference AscendC combine/dispatch v2/v3 与 `common/moe` 共 41 个 `.h/.cpp` 文件（含 `moe_distribute_combine_v2_a5_roce.h` 4605 行、`SendReadyGroups`、`SENDER_MAX_GROUP_TOKENS=16`）
- `reference_scripts/`：`bench.py`、`reference.py`、`grid_report.py` 等参考评测脚本

## 关键参考数据（官方汇总，µs）

H4096/E640 BS512 balanced：D 202.130 / C 204.679；trace：D 198.819 / C 223.787。
对比当前 R46 BS512 clean：D 172.569 / C 240.388（参考 Combine 快约 35.7 µs，但 workload/seed 口径不同，仅作方向性参考；请结合 op_summary/task_time 分析 combine 流水差距）。
