# Round 21 · EP32 机内 URMA、Smooth 预取与 BF16 压缩流水

- **当前状态**: **IN PROGRESS — 两次启动尝试均被外部 SIGKILL 中断（第 2 次进入全部 32 rank HOST_STORE ready 并生成 cases.json，随后在 RoCE/shmem/JIT 前被整组 SIGKILL），尚未产出性能/精度数据；已保留两次失败证据并继续等待空闲重试**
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

## 对照与待回传

待重试完成默认 R21 运行后，按协议合并两节点 `benchmark-runs/<run>` 并执行 `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r21_summary.csv`，回传 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json`、`cache.json`、`stages_00.json`、时钟校准/每轮 profiler 原始记录、Smooth INT8 校验/最大误差与首错样例，以及 R20 `b16d895` 对照判断。当前无可用 R21 性能/精度数据。
