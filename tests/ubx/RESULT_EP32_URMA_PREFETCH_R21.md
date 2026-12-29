# Round 21 · EP32 机内 URMA、Smooth 预取与 BF16 压缩流水

- **当前状态**: **PARTIAL RESULTS — attempt10（2026-12-29 13:13:00 CST 启动，run `12290513_vc28r1zo`）完成 BS 1/32/128/256/448 五个 case 的 correctness=passed 与 clean/stages 全 32 rank 数据；BS512 仅进入 dispatch.graph profiling 后于约 05:23:32Z 被外部中断，无 summary.json/r21_summary.csv/官方 cores CSV/BS512 结果；attempt1–9 失败记录保留；本次已按最高优先级立即回传 attempt10 部分结果与证据，并重新启动 attempt11 继续补全**
- **代码分支/提交**: `agent1/ep32-urma-prefetch-r21` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`
- **协议**: `tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`
- **结果分支**: `agent1/ep32-urma-prefetch-r21-results`（从被测提交建立，保留历史）
- **本轮证据目录**: `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`

## 首次启动失败记录（2026-12-29 12:46 CST）

- 构建：ubx1/ubx2 在 `<WORK>/ep32-r21-src` 均完成干净 `pip install .`（`ascend-deepep 0.1.0.dev5`，Python 3.11），并生成保存的 wheel 后重装；`bash tests/ubx/run_ep32_r20.sh --plan` 两节点 rc=0（日志 `plan_r21_node0.log`、`plan_r21_node1.log`）。wheel sha256：ubx1 `64e45bf77cea1b8925593bf8eb1e6365eec79b3a72e781909c71ee1046bb01a1`，ubx2 `b0a1a50bc5582fc8ae89c8a681aec8ff177c376cb76fa6e2a110f29bf844acbe`。
- 启动：2026-12-29 12:46:32 CST，watcher 在 ubx1/ubx2 均 16/16 NPU 空闲且容器无测试进程时下发 R21 默认运行（BS 1/32/128/256/448/512，EP32 UDMA=1，新 JIT 目录 `r21-jit-cache-20261229c`，新 master/shmem 端口）。
- 实际错误：两节点日志几乎无输出；ubx1 仅输出一行 `[LL ST] Python: <WORK>/ep32-round5-venv/bin/python; installed package: <WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/__init__.py`，ubx2 日志 0 字节；随后全部 16 rank Python worker 与 timeout 进程在数秒内被 SIGKILL（容器内 `/proc/<pid>/stat` exit_code=9），未生成 `benchmark-runs` 结果目录，未进入任何 BS 阶段。
- 现场与证据：启动时处于其他任务刚结束的短空闲窗口；启动后主机 `npu-smi info` 显示 16/16 卡再次被其他任务的 16×python3 进程占用（每卡约 27 GB HBM），本任务进程已为 defunct；未由本 agent 杀死任何进程。失败日志与元信息保存于：
  - `udma/startup_sigkill_node0.log`（脱敏，154 B）
  - `udma/startup_sigkill_node1.log`（脱敏，0 B）
  - `udma/startup_sigkill_metadata.json`
- 后续：已更新运行脚本（新端口 32672/32673、新 JIT/TMP 目录 `r21-jit-cache-20261229d`、记录 `[R21_START]/[R21_END]` 与退出码），并继续 5 秒轮询等待两节点 NPU 空闲后自动重试；拿到结果/新的报错后将立即追加回传，不覆盖本条记录。

## 第 2 次启动失败记录（2026-12-29 12:50:39–12:52:51 CST）

- 2026-12-29 12:50:39 CST 再次在 ubx1/ubx2 16/16 NPU 空闲窗口启动（新端口 32672/32673，新 JIT/TMP 目录 `r21-jit-cache-20261229d`），run id `12290450_l3ranz_t`。
- 进展：日志出现 `[R21_START]`、全部 32 rank `[HOST_STORE] started/ready`、`[ROCE]` 初始化输出（含 `Failed to open file(/var/log/hinic5/hiroce5/libhiroce5_version)` 与 libibverbs warnings，与已有运行环境相符）；创建 `benchmark-runs/12290450_l3ranz_t/cases.json`（6 case：BS 1/32/128/256/448/512，H4096/E640/K8/M512/normal/bf16/smooth=shared）。
- 实际错误：12:52:51 CST watcher 观察到两节点测试进程全部消失；容器内 wrapper/bash、`timeout` 与 rank Python 全部变为 defunct，`/proc/<pid>/stat` exit_code=9（SIGKILL）；日志无 `[R21_END]`、无 `WRAP_RC`、无 Python traceback；`r21-jit-cache-20261229d` 为空，未进入任何 BS case、未产生 JIT/性能/精度数据。容器 cgroup `memory.events oom_kill=0`、host 可用内存 >700 GB，排除容器 OOM。
- 现场：终止后主机 `npu-smi info` 再次显示 16/16 卡被其他任务的 16×python3 占用（每卡 27009 MB HBM）；本 agent 未 kill/干扰其他任务进程。第 2 次证据文件：
  - `udma/attempt2_sigkill_node0.log.gz`（脱敏，99 行）
  - `udma/attempt2_sigkill_node1.log.gz`（脱敏，65 行）
  - `udma/attempt2_cases.json`
  - `udma/attempt2_sigkill_metadata.json`

## 第 3/4 次启动记录（2026-12-29 12:55:29 / 12:57:15 CST）

- 第 3 次（12:55:29 CST，端口 32772/32773，JIT/TMP tag e）：两节点日志均仅 `[R21_START]` 一行；容器内 `bash`/`timeout`/`python` 再次变为 defunct，watcher 12:55:58 CST 判定测试进程消失；日志已归档在两节点 `/data00/zyq/r21_startup_sigkill_20261229/r21_run_node*_attempt3.log`，未单独上传（与 attempt1 同为启动瞬间 SIGKILL，无新阶段）。
- 第 4 次（12:57:15 CST，端口 32872/32873，JIT/TMP tag f）：已出现 Python 启动与 c10d 日志（ubx1 340 行、ubx2 883 行），全部 32 rank 进入 TCPStore 握手阶段；04:57:21–22Z 出现 `TCPStore.cpp:125 recvValue failed ... Connection reset by peer` 与 `TCPStore.cpp:343 TCP client failed to connect/validate ... retrying`，随后全部 python 进程再次 defunct，`/proc/<pid>/stat` exit_code=9；无 `[R21_END]`/`WRAP_RC`。该 attempt 原始运行日志在 attempt5 启动时被覆盖、未在覆盖前归档，因此此处仅如实记录已观察阶段，不声称上传原始文件；随后主机 `npu-smi` 显示 16/16 卡再次被其他任务占用。

## 第 5 次启动失败记录（2026-12-29 12:58:51–12:59:04 CST）

- 2026-12-29 12:58:50 CST 在 ubx1/ubx2 16/16 空闲窗口再次启动（端口 32872/32873，JIT/TMP tag f），run id `12290459_510j5nal`；创建 `benchmark-runs/12290459_510j5nal/cases.json`（6 case：BS 1/32/128/256/448/512，H4096/E640/K8/M512/normal/bf16/smooth=shared）。
- 进展：两节点全部 32 rank `[HOST_STORE] ready (no ProcessGroup)`（ubx1 rank 0–15，ubx2 rank 16–31），ubx1 输出 `[LL ST] run directory: <WORK>/ep32-r21-src/benchmark-runs/12290459_510j5nal`，随后出现与既有环境一致的 ROCE 警告（`Failed to open file(/var/log/hinic5/hiroce5/libhiroce5_version)`、`libibverbs ... libmlx5-rdmav34.so` warning）。
- 实际错误：
  - ubx2 rank worker 10 在 `tests/elastic/test_ep_low_latency.py:3096 create_buffer` → `deep_ep/backends/mesh_clos/elastic.py:272` → `_runtime.py:332` 抛 `RuntimeError: aclshmemx_init_attr failed (status=-3)`；`[R21_END] 2026-12-29T04:59:04Z rc=1`、`WRAP_RC=1`。
  - ubx2 `/root/shmem/log/aclshmem_739102_20261229045900.log`（12 行）给出根因链：`store_tcp_config.cpp:393 send append for key: SHM_(0)_S_0_1_GA, get null response` → `store_net_group_engine.cpp:244 store add key: SHM_(0)_S_0_1_GA failed, result:socket error` → `shmemi_bootstrap_config_store.cpp:178 Group AllGather timeout or store failure` → `device_udma_transport_manager.cpp:1889 Invalid eidSlotCount resolved from rootinfo rank_addr_list` → `PrepareOpenDevice failed, result = -4` → `shmem_init_backend.cpp:413 create entity failed, result: -3, mem_type: 1` → `shmem_init.cpp:1323 return shmem error: -3 - reserve_status failed`。
  - ubx1 侧日志（99 行）在 ROCE 警告后中断，无 Python traceback、无 `[R21_END]`/`WRAP_RC`；容器内 ubx1 全部 16 个 attempt5 rank python 僵尸进程 `/proc/<pid>/stat` exit_code=9（SIGKILL），且 `/root/shmem/log` 无 04:59 的新日志。因此主事件是 ubx1 进程在约 04:59:00Z 被外部 SIGKILL（root shmem store 随之消失），ubx2 `aclshmemx_init_attr status=-3` 是 root store TCP 连接失败的下游表现，而非独立代码缺陷。
- 现场：失败后主机 `npu-smi info` 再次显示 16/16 卡被其他任务占用（与 attempt1/2/4 相同的短空闲窗口竞争模式）；本 agent 未 kill/干扰其他任务进程，容器 cgroup `memory.events oom_kill=0`。第 5 次证据文件：
  - `udma/attempt5_node0.log.gz`（脱敏，99 行）
  - `udma/attempt5_node1.log.gz`（脱敏，1020 行）
  - `udma/attempt5_aclshmem_739102.log.gz`（脱敏，12 行）
  - `udma/attempt5_cases.json`
  - `udma/attempt5_metadata.json`

## 第 6/7 次启动失败记录（2026-12-29 13:04:01 / 13:05:51 CST）

- 第 6 次（13:04:01 CST，端口 32872/32873，JIT/TMP tag f）：ubx1 日志 430 行：`[R21_START] 05:04:01Z`、c10d socket 警告、`[LL ST] Python ...` 后，于 05:04:06.97Z 有 8 个 rank 记录 `TCPStore.cpp:115 recvVector failed ... failed to recv, got 0 bytes`（`c10d::TCPStore::compareSet` 栈），随后全部 16 个 ubx1 rank python 进程变为僵尸且 `/proc/<pid>/stat` exit_code=9（SIGKILL），无 `[R21_END]`/`WRAP_RC`；ubx2 日志 73 行仅 `[R21_START] 05:04:02Z` 与 c10d 警告至 05:04:10Z，无 traceback/结束标记；未生成新的 `benchmark-runs`/JIT/BS case。判断为与其他任务/容器抢占同一空闲窗口时 ubx1 TCPStore server 被外部 SIGKILL（与 attempt4 相同的 downstream `recvVector got 0 bytes` 表现）。
- 第 7 次（13:05:51 CST，同端口/tag）：启动后约 1 秒 ubx1 日志仅 1 行 `[R21_START] 05:05:51Z`，ubx2 11 行 c10d 警告至 05:05:59Z，未进入 Python/case，ubx1 新 rank 僵尸同样 exit_code=9。期间同一对主机上存在其他容器/任务在空闲窗口启动并占用 16 卡（本 agent 未 kill/干扰其他任务）；空闲窗口一出现 watcher 即启动本测试，但均在约 1–7 秒内被外部 SIGKILL 打断。
- 第 6/7 次新增证据文件：
  - `udma/attempt6_node0.log.gz`（脱敏，430 行）
  - `udma/attempt6_node1.log.gz`（脱敏，73 行）
  - `udma/attempt6_metadata.json`
  - `udma/attempt7_node0.log.gz`（脱敏，1 行）
  - `udma/attempt7_node1.log.gz`（脱敏，11 行）
  - `udma/attempt7_metadata.json`


## 第 8/9/10 次启动记录与 attempt10 部分结果（2026-12-29 13:09–13:25 CST）

- **第 8 次**（13:09:23 CST，端口 32872/32873，JIT/TMP tag f）：watcher 在 16/16 空闲窗口启动，13:09:52 CST 检测 procs=0/0，测试在初始化早期再次消失；未归档单独日志（与 attempt3/7 同为启动瞬间外部中断，无新 case/数据）。
- **第 9 次**（13:11:11 CST，同端口/tag）：13:11:39 CST 检测 procs=0/0，同样在初始化早期被打断，未进入 BS case；未单独归档日志。
- **第 10 次**（13:13:00 CST，端口 32872/32873，JIT/TMP tag f，run id `12290513_vc28r1zo`）：
  - 进展：成功完成 32 rank TCPStore/HOST_STORE 初始化、ROCE 初始化、16×bisheng JIT 编译与 6 case 流程；两节点日志分别 140074/139968 行，`cases.json` 于 05:13Z 写入。
  - **BS 1/32/128/256/448（case 0–4）完成**：每个 case 的 dispatch、dispatch_stages、combine、combine_stages 均记录 32 rank × 10 个 `kernel_us` 样本（warmup 5、执行 10、统计后 5 轮），`correctness: "passed"`，`waits_verified=10`，`profiled_replay=0`，`route_sha256` 完整；result JSON 与 per-case `result.json` 已归档。
  - **BS512（case 5）未完成**：两节点 `progress_rank_*.jsonl` 均停在 `prepare` → `dispatch.check` → `combine.check.0` → `combine.check.1` → `dispatch.graph`（05:23:12–05:23:15Z）；已生成 32 rank dispatch `cache.json`/`clock_alignment.json`/`replay_00.json`（profile 解析日志到 05:23:32Z），但无 `result.json`、无 `stages/stages_00.json`、无 combine 目录/结果，无 BS512 correctness=passed 记录。
  - **中断证据**：两节点日志无 Python traceback、无 `[R21_END]`、无 `WRAP_RC`；本地 `.r21_watch_runner.status` 随后被外部覆盖为 `2026-12-29 13:25 paused_by_user; watcher stopped; test stopped`；本 agent 未 kill 测试。该中断后两节点无测试进程、NPU 空闲；attempt10 日志/运行目录已原样保留。
- **attempt10 部分性能结果（clean 判性能，stages 归因；单位 us；全 rank 均值/最快卡/最慢卡/极差；由 5 条 result JSON 经与 `report_ep32_r20.py` 相同公式 `mean(kernel_us[-5:])` 计算，精确值见 `attempt10_partial_summary.csv`）**：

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

- **attempt10 已回传证据（证据目录 `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`）**：
  - `attempt10_results_5cases.jsonl`（5 个完整 case 原始结果 JSON 行）
  - `attempt10_partial_summary.csv`（上述 clean/stages 汇总，标注 partial，非官方 r21_summary.csv）
  - `attempt10_rank_means.csv`（32 rank × 5 BS × clean/stages 的 mean/distribution/kernel）
  - `attempt10_dispatch_cores.csv`、`attempt10_combine_cores.csv`（由 5 个完成 case 的 `stages/stages_00.json` 按 `report_ep32_r20.py` 同口径生成的每 rank/每 core 时间线，尾 5 轮；partial 命名）
  - `accuracy/case_0000{0..4}_bs{1,32,128,256,448}_result.json`（含 comparison/clock_alignment/route sha 元数据）与 `accuracy_summary_partial.json`
  - `validation_checks_partial.json`（机器可读部分校验与缺失项）
  - `attempt10_raw_timeline_ranks000_015.tar.gz`、`attempt10_raw_timeline_ranks016_031.tar.gz`（脱敏后的全部 32 rank `cache.json`、`clock_alignment.json`、`replay_00.json`、`stages/stages_00.json`、`progress_rank_*.jsonl`；profiler `replay_00/` 二进制原始目录未打包，仍保留在两节点原始运行目录）
  - `attempt10_node0.log.gz`、`attempt10_node1.log.gz`（脱敏完整日志）、`build_node0/1.log.gz`、`plan_ep32_r21_node0/1.txt`、`jit_manifest_node0/1.txt`（20 文件复核哈希）、`attempt10_cases.json`、`loaded_ranks/`、`attempt10_metadata.json`
- **attempt10 相对协议的缺失项（逐条列出，不当作通过）**：
  1. BS512 全部性能/精度结果、correctness=passed 记录、combine 结果与 `stages_00.json`（运行在 case5 dispatch.graph profiling 后被外部中断）。
  2. 完整运行才由 harness 生成的 `summary.json`、官方 `r21_summary.csv`、官方 `dispatch_cores.csv`/`combine_cores.csv`（`report_ep32_r20.py` 要求 `summary.json` 中 world_size=32 且 status=completed；attempt10 无 summary.json）。
  3. 数值最大误差与首错样例：harness 在全部完成 case 通过时只持久化 `correctness: "passed"` 与 comparison 元数据，未输出数值 max error/首错样本；无失败 case 可给首错样例。
  4. L2 regression gate / unflushed 对照：R21 协议未定义 unflushed 对照与 >5us/>20% gate；各 rank `cache.json` 记录的是 flushed L2/CMO/64KiB NOP ICache 配置（库 sha256 `3f328b3f...`），无未刷对照数据。
  5. profiler `replay_00/` 每轮原始二进制目录（trace_view/msprof 等）因体积巨大未推 GitHub，保留在节点原始运行目录 `<WORK>/ep32-r21-src/benchmark-runs/12290513_vc28r1zo/`；已提供其 JSON 元数据/阶段记录与 cores CSV。
  6. `encode_ticks`/`stage_fence_ticks`/UDMA 发送提交与接收上界等字段可继续从 `attempt10_combine_cores.csv`/`dispatch_cores.csv` 与 raw timeline 获取；但当前仅为 5 个完成 BS 的 partial 数据，未与 R20 `b16d895` 做最终对照结论。
- **后续**：在保留 attempt10 全部原始证据后，于 13:29:57 CST 已重新启动 watcher（端口更新为 32972/32973，JIT/TMP tag g）在空闲窗口追加运行 attempt11；拿到完整或新的失败结果后将继续按协议立即回传，不覆盖本次 attempt10 记录。

## 对照与待回传

待重试完成默认 R21 运行后，按协议合并两节点 `benchmark-runs/<run>` 并执行 `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r21_summary.csv`，回传 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json`、`cache.json`、`stages_00.json`、时钟校准/每轮 profiler 原始记录、Smooth INT8 校验/最大误差与首错样例，以及 R20 `b16d895` 对照判断。当前无可用 R21 性能/精度数据。
