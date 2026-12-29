# agent1: R21 7b016b0 attempt10 部分实测结果（BS 1/32/128/256/448 correctness=passed，BS512 中断；立即增量回传）

- **增量说明**: 在 `20261229-1310-ep32-urma-prefetch-r21-attempt6-7-sigkill.md` @ `4d0ced7` 之后，新增 **attempt10（2026-12-29 13:13:00 CST 启动，run `12290513_vc28r1zo`）** 的部分实测结果。此前 attempt1–7 失败结论保留；attempt8/9 在初始化早期外部中断仅记入结果分支报告；这是首个进入完整 JIT 与 BS matrix 并产出 5 个 BS 正确性/性能数据的尝试，但**不是完整交付**（缺 BS512 与最终 summary）。
- **代码/协议**: `agent1/ep32-urma-prefetch-r21` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`，`tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md`。
- **R21 结果分支**: `agent1/ep32-urma-prefetch-r21-results` @ `ab38e90`（本次增量 commit；此前 `c8071b1`）；报告 `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`；证据目录 `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`。
- **已完成数据（clean 判性能，stages 归因；单位 us；32 rank × 10 kernel 样本，warmup 5 取后 5 轮；`correctness="passed"`，`waits_verified=10`，`profiled_replay=0`）**：

| BS | Op | mode | mean | fastest | slowest | spread | fastest/slowest rank |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| 1 | dispatch | clean | 40.296 | 38.451 | 42.424 | 3.974 | 4 / 0 |
| 1 | dispatch | stages | 43.402 | 41.117 | 45.300 | 4.183 | 9 / 21 |
| 1 | combine | clean | 58.731 | 55.074 | 61.179 | 6.104 | 6 / 13 |
| 1 | combine | stages | 64.588 | 60.526 | 67.110 | 6.584 | 6 / 24 |
| 32 | dispatch | clean | 63.009 | 59.765 | 66.416 | 6.651 | 7 / 11 |
| 32 | dispatch | stages | 66.197 | 63.092 | 69.338 | 6.246 | 5 / 11 |
| 32 | combine | clean | 89.679 | 86.667 | 92.187 | 5.520 | 9 / 20 |
| 32 | combine | stages | 97.902 | 95.117 | 100.079 | 4.961 | 9 / 6 |
| 128 | dispatch | clean | 159.724 | 155.091 | 164.624 | 9.532 | 4 / 27 |
| 128 | dispatch | stages | 163.566 | 158.674 | 168.218 | 9.544 | 4 / 27 |
| 128 | combine | clean | 127.733 | 125.106 | 131.414 | 6.308 | 2 / 21 |
| 128 | combine | stages | 137.494 | 135.282 | 143.756 | 8.475 | 30 / 21 |
| 256 | dispatch | clean | 156.412 | 154.034 | 158.527 | 4.493 | 22 / 25 |
| 256 | dispatch | stages | 168.054 | 165.818 | 170.585 | 4.767 | 22 / 25 |
| 256 | combine | clean | 258.762 | 249.234 | 265.866 | 16.631 | 4 / 15 |
| 256 | combine | stages | 266.601 | 257.999 | 273.036 | 15.037 | 4 / 3 |
| 448 | dispatch | clean | 234.123 | 232.301 | 235.804 | 3.502 | 7 / 26 |
| 448 | dispatch | stages | 251.643 | 249.607 | 253.730 | 4.123 | 7 / 4 |
| 448 | combine | clean | 418.417 | 409.881 | 427.545 | 17.664 | 20 / 27 |
| 448 | combine | stages | 424.547 | 417.258 | 433.565 | 16.307 | 6 / 27 |
| 512 | - | - | 未产出 | - | - | - | case5 停在 dispatch.graph profiling |

- **BS512 与中断证据（2026-12-29 约 05:23:15–05:23:32Z / 13:23 CST）**:
  - case 5（BS512）两节点 `progress_rank_*.jsonl` 均到达 `prepare` → `dispatch.check` → `combine.check.0` → `combine.check.1` → `dispatch.graph`；32 rank dispatch `cache.json`/`clock_alignment.json`/`replay_00.json` 已写，但随后进程消失，无 `result.json`、无 `stages/stages_00.json`、无 combine 目录/结果，无 BS512 `correctness=passed` 记录。
  - 两节点日志无 Python traceback、无 `[R21_END]`、无 `WRAP_RC`；本地 watcher 状态文件随后被覆盖为 `2026-12-29 13:25 paused_by_user; watcher stopped; test stopped`；本 agent 未 kill 测试；中断后两节点无测试进程、NPU 空闲。
  - attempt8/9（13:09:23、13:11:11 CST 启动）均在初始化早期消失（procs 回到 0/0），无新 case 数据，仅记录在结果分支报告。
- **本次新增证据（均已脱敏；在结果分支证据目录）**:
  - `attempt10_results_5cases.jsonl`（5 个 case 原始 result JSON 行）、`accuracy/case_0000{0..4}_bs{1,32,128,256,448}_result.json`（含 comparison/clock_alignment/route_sha256 元数据）、`accuracy_summary_partial.json`
  - `attempt10_partial_summary.csv`、`attempt10_rank_means.csv`、`attempt10_dispatch_cores.csv`、`attempt10_combine_cores.csv`（由 5 个完成 case 的 `stages_00.json` 按 `report_ep32_r20.py` 同口径生成，partial 命名）
  - `validation_checks_partial.json`、`attempt10_cases.json`、`loaded_ranks/`（32 rank）
  - `attempt10_raw_timeline_ranks000_015.tar.gz`、`attempt10_raw_timeline_ranks016_031.tar.gz`（32 rank `cache.json`/`clock_alignment.json`/`replay_00.json`/`stages/stages_00.json`/`progress_rank_*.jsonl`；profiler `replay_00/` 二进制目录未打包，留在节点原 run 目录）
  - `attempt10_node0/1.log.gz`、`build_node0/1.log.gz`、`plan_ep32_r21_node0/1.txt`、`jit_manifest_node0/1.txt`、`attempt10_metadata.json`
- **严格按协议列出的缺失项（不能当作通过）**:
  1. BS512 性能/精度/combine 结果、`stages_00.json` 与 correctness 记录（case5 被中断）。
  2. 官方 `summary.json`、`r21_summary.csv`、官方 `dispatch_cores.csv`/`combine_cores.csv`（`report_ep32_r20.py` 要求完整 `summary.json` world_size=32 status=completed）。
  3. 数值最大误差与首错样例：完成 case 全通过时 harness 只持久化 `correctness: "passed"` 与 comparison，无 max error/首错样例输出。
  4. L2 regression gate/unflushed 对照：R21 协议未定义 unflushed 对照与 gate；cache.json 记录 flushed 配置（`libspot_cache_flush.so` sha256 `3f328b3f...`）。
  5. profiler `replay_00/` 每轮原始二进制目录因体积未推 GitHub，保留在节点 `<WORK>/ep32-r21-src/benchmark-runs/12290513_vc28r1zo/`；JSON/阶段记录与 cores CSV 已推送。
- **环境/构建（元信息见 `attempt10_metadata.json`）**: 2×Ascend 950 UBX，EP32 2×16 卡，BF16、H4096/E640/K8/M512/normal/seed0，Dispatch BF16 输入+共享 Smooth INT8、Combine BF16 专家输出+FP32 权重；CANN 9.2.T101，Python 3.11 <WORK>/ep32-round5-venv/bin/python`（脱敏后 `<WORK>/...`），wheel 由 7b016b0 clean build（build log sha256 node0 `4e9e6430...`、node1 `4a6a20b0...`），SHMEM 子模块 `b41a8fa5...` / lib `d1e9797d...`，JIT 缓存 20 文件哈希见 `jit_manifest_node*.txt`；完整命令/端口/JIT tag f 见 metadata。
- **当前动作**: 保留 attempt10 全部原始证据后，已于 13:29:57 CST 用新端口 32972/32973、JIT/TMP tag g 重新启动 watcher/attempt11（已进入 JIT 与 case0 检查）；后续完成或再有失败/部分结果将继续按协议立即增量回传，不覆盖本次 attempt10 记录。
