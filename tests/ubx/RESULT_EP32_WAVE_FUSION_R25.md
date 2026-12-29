# EP32 R25 · 分块 Dispatch 与压缩小计回传 结果

- 公开仓：`Zhangyq-1999/DeepEP-Ascend`
- 源码分支/完整 SHA：`agent1/ep32-wave-fusion-r25` @ `160a51e1441241da06880b5a324274fdef30971d`
- 结果分支：`agent1/ep32-wave-fusion-r25-results`
- 数据目录：`tests/ubx/results/ep32-wave-fusion-r25/160a51e1441241da06880b5a324274fdef30971d/udma/12290828_5lcuc3bc/`
- 环境：2×16 Ascend 950（world 32，`NODE_RANK` 0/1，`MASTER_PORT=33200`），H4096/E640/TopK8/cap512/normal seed0，BF16 输入、Shared Smooth INT8 Dispatch、Combine BF16 专家输出
- 配置：`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF`
- 版本：CANN `9.2.T101`，Python `3.11.18`，torch `2.7.1+cpu`，torch_npu `2.7.1.post11.dev20261111`，shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809 (v1.7.0-79-gb41a8fa5)`
- Wheel sha256：node0 `36b856330663463de094167732b3d5307baeb869056aabdc96dc57a6b2e6e250`，node1 `42456894d3b22e7737b198b81db9a6c2527a328125c53a449641cf3d95a4b878`（两机同 SHA 各自构建）
- 测量方法：StaticKernel + ACLGraph 图回放，`--clock-align --clock-align-mode graph`，每轮分核读、独立 D2D、CMO 刷 L2、激活回填、64KiB NOP 刷 ICache，预热 5 + 测 10，取后 5 次 32 卡均值，仅统计目标 kernel
- 命令：`bash /work/run_r25_node.sh <0|1>` → `timeout -k 30 3300 bash tests/ubx/run_ep32_r20.sh 1 32 64 128 256 448 512`
- 退出码：两机 `rc=0`，7 档 `correctness=passed`（32/32 rank）

## 尝试记录

| attempt | run-id | 状态 | 说明 |
|---:|---|---|---|
| 1 | `12290802_mypz0cv5` | 外部终止 | 16:02 起跑 32 rank host-store 就绪，约 16:04 进程全部消失，日志无 `WRAP_RC`、无报错/Traceback；只留下 `cases.json` 与首错前后的节点日志（`attempt1_12290802_mypz0cv5/`） |
| 2 | `12290828_5lcuc3bc` | 完成 | 16:28 起跑，7 档全部通过并产出完整 profile/summary |

## 冷测结果（clean，32 卡后 5 轮均值，µs）

| BS | 正确性 | Dispatch | D 最快/最慢卡 | D 极差 | Combine | C 最快/最慢卡 | C 极差 |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | passed | 39.184 | 37.531 / 40.825 | 3.293 | 62.744 | 58.629 / 64.955 | 6.326 |
| 32 | passed | 56.723 | 55.120 / 59.470 | 4.350 | 82.545 | 80.876 / 84.587 | 3.711 |
| 64 | passed | 71.069 | 68.731 / 73.443 | 4.712 | 100.535 | 96.692 / 106.447 | 9.755 |
| 128 | passed | 94.485 | 92.832 / 95.825 | 2.993 | 128.949 | 125.600 / 132.760 | 7.160 |
| 256 | passed | 139.181 | 135.854 / 141.917 | 6.063 | 202.107 | 197.716 / 206.079 | 8.364 |
| 448 | passed | 208.746 | 206.076 / 210.848 | 4.772 | 307.469 | 301.175 / 318.422 | 17.247 |
| 512 | passed | 232.653 | 224.714 / 236.310 | 11.595 | 345.811 | 336.740 / 360.148 | 23.408 |

`stages` 诊断口径见 `r25_summary.csv`，不参与冷测均值。

## 对照 R23（`ad63ddd` clean，µs）

| BS | R23 Dispatch | R25 Dispatch | ΔD | R23 Combine | R25 Combine | ΔC |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 37.80 | 39.18 | +1.38 | 61.14 | 62.74 | +1.60 |
| 32 | 44.26 | 56.72 | +12.46 | 115.47 | 82.54 | -32.93 |
| 128 | 83.77 | 94.48 | +10.71 | 163.97 | 128.95 | -35.02 |
| 256 | 132.47 | 139.18 | +6.71 | 234.78 | 202.11 | -32.67 |
| 448 | 201.87 | 208.75 | +6.88 | 342.74 | 307.47 | -35.27 |
| 512 | 227.07 | 232.65 | +5.58 | 378.69 | 345.81 | -32.88 |

R25 新增 BS64（Dispatch 71.07 / Combine 100.53）。Combine 在 BS32 及以上稳定快约 33–35 µs；Dispatch 略慢 5.6–12.5 µs。R25 同时调整了传输、压缩和调度，整核差值不能单独归因于小计压缩。

## `combine_unflushed` 对照（略过刷缓存与激活回填，仅诊断，µs）

| BS | Combine cold | Combine unflushed | 差值 | 占比 | 触发 L2 专项 |
|---:|---:|---:|---:|---:|---:|
| 1 | 62.744 | 58.412 | 4.332 | 7.42% | 是（>3 µs） |
| 32 | 82.545 | 77.285 | 5.260 | 6.81% | 是（>3 µs） |
| 64 | 100.535 | 95.427 | 5.108 | 5.35% | 否 |
| 128 | 128.949 | 123.618 | 5.331 | 4.31% | 否 |
| 256 | 202.107 | 198.383 | 3.724 | 1.88% | 否 |
| 448 | 307.469 | 304.455 | 3.014 | 0.99% | 否 |
| 512 | 345.811 | 343.649 | 2.163 | 0.63% | 否 |

### L2 专项（BS1 / BS32）

- BS1：冷测 62.744 µs，未刷缓存 58.412 µs，差 4.33 µs（7.4%），超过协议 BS1 的 3 µs 阈值；BS32 同样超出 5.26 µs（6.8%），且满足 >5 µs 与 >20% 中的 5 µs 项但未达 20%。
- BS64 以上差值随规模下降（BS512 仅 2.16 µs / 0.63%），说明差异主要在每轮冷启动的 L2/ICache 状态而非稳态数据通路；该对照含 ICache 差异，不能等同于纯 L2 容量效应。
- 后续可按专家输入、压缩暂存、收件区、局部结果、标记轮询项做专项；本轮原始 trace 已留在测试机，可按 `clock_graph/.../stages_00.json` 逐核复盘。

## 时钟与缓存校验

- `clock_alignment.csv`：448 行（7 档 × 2 算子 × 32 rank），全部 `state=ready`、`records_complete=true`、`valid_samples=10`、`iterations=10`。
- `node0/`、`node1/` 下各有 `cache_reports_node*.tar.gz`，包含每档每算子每 rank 的 clean/stages `cache.json`（`l2_fill_flush` + `nop_64k_icache_flush`，库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`）。
- 日志中无失败/精度告警；常规 libibverbs / hiroce5 告警与历史轮次一致。

## 回传文件

- 汇总：`summary.json.gz`、`r25_summary.csv`、`ranks.csv`、`iterations.csv`、`combine_cache.csv`
- 逐核 CSV（gzip）：`dispatch_cores.csv.gz`、`combine_cores.csv.gz`（每档每算子 32 卡 × 5 轮 × 56 核）
- 每档正确性与明细：`case_0000{0..6}/normal/result.json.gz`
- 缓存报告：`node0/cache_reports_node0.tar.gz`、`node1/cache_reports_node1.tar.gz`
- 时钟校准：`clock_alignment.csv`
- 节点日志（脱敏）：`node0/r25_{build,plan,run}_node0.log.gz`、`node1/r25_{build,plan,run}_node1.log.gz`
- 元数据：`metadata.json`、`node0/wheel_node0.sha256`、`node1/wheel_node1.sha256`
- 首次尝试：`attempt1_12290802_mypz0cv5/{cases.json,node0/r25_run_node0_attempt1.log.gz,node1/r25_run_node1_attempt1.log.gz}`
- 原始 `clock_graph` profiler trace、完整 `benchmark-runs/12290828_5lcuc3bc` 留在测试机，未入库。
