# Round 23 · EP32 Reference Header Baseline — attempt2 COMPLETE

- 协议：`tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`
- 源码分支/commit：`agent1/ep32-ref-header-baseline` — `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`
- 结果分支：`agent1/ep32-ref-header-baseline-results`
- 状态：**COMPLETE，6/6 BS 正确性通过**
- run_id：`12290639_19h8k4gw`（attempt2；attempt1 初始化失败证据保存在同目录 `12290634_ki9fq2tf/`）
- 环境/口径：ubx1+ubx2 2×16 Ascend 950，H4096/E640/K8/M512，BF16，Smooth shared INT8 dispatch，normal route，`DEEPEP_EP32_UDMA=0`，`--ep32-stages`，clock-align graph，L2/ICache flush；warmup 5 / iters 10 / perf-tail 5
- 运行命令：`bash /data00/zyq/run_r23_node.sh <0|1>`（内部 `bash tests/ubx/run_ep32_r20.sh`，详细参数见 attempt1 文档）

## Clean 结果（us，32 rank）

| BS | Dispatch mean | Dispatch min/max rank | Combine mean | Combine min/max rank |
|---:|---:|---:|---:|---:|
| 1 | 37.80 | 35.44 / 39.52 | 61.14 | 57.10 / 63.13 |
| 32 | 44.26 | 43.62 / 44.88 | 115.47 | 107.38 / 120.21 |
| 128 | 83.77 | 83.13 / 84.34 | 163.97 | 158.57 / 170.59 |
| 256 | 132.47 | 130.80 / 133.78 | 234.78 | 228.35 / 240.38 |
| 448 | 201.87 | 200.93 / 202.94 | 342.74 | 336.31 / 352.09 |
| 512 | 227.07 | 225.69 / 228.23 | 378.69 | 367.29 / 388.65 |

- Dispatch 与 Combine 每个 case 均为 `correctness=passed`。
- BS512 Dispatch 227.07us / Combine 378.69us；R23 Combine BS512 低于原 EP32 base 的 393.80us。
- 完整原始统计见同目录 `summary.csv`。

## 证据

- 汇总：`tests/ubx/results/ep32-ref-header-baseline/ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479/mte/12290639_19h8k4gw/summary.csv`
- 节点运行目录：ubx1 `/data00/zyq/ep32-r23-src/benchmark-runs/12290639_19h8k4gw/`；ubx2 对称路径。
- 节点日志：ubx1 `/data00/zyq/r23_run_node0.log`；ubx2 `/data00/zyq/r23_run_node1.log`。
- attempt1 初始化失败报告/证据保留于 `12290634_ki9fq2tf/`。
