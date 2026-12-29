# agent1: R21 7b016b0 第 2 次启动在 HOST_STORE/cases.json 之后被整组 SIGKILL（仍无性能/精度数据，继续等待空闲重试）

- **增量说明**: 本条为 R21 `agent1/ep32-urma-prefetch-r21`（7b016b0）第 2 次启动失败增量报告。第 1 次启动 SIGKILL 报告见 `20261229-1249-ep32-urma-prefetch-r21-startup-sigkill.md`；R20 b16d895 全矩阵完成结论仍保留（`20261229-1239-ep32-full-migrate-r20-b16d895-complete.md` @ `a2dde2e`）。目前仍**没有 R21 任何性能/精度/缓存/JIT 数据**。
- **代码/协议**: `agent1/ep32-urma-prefetch-r21` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`，`tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md`。
- **结果分支/报告/证据**: `agent1/ep32-urma-prefetch-r21-results` @ `5273c4f6aca80fe3029aa6785cc147dcf57369f7`；报告 `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`；证据目录 `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`（新增 `attempt2_sigkill_node0.log.gz`、`attempt2_sigkill_node1.log.gz`、`attempt2_cases.json`、`attempt2_sigkill_metadata.json`；第 1 次日志与元信息保留）。
- **第 2 次执行时间线（2026-12-29 CST）**:
  - 12:50:39 在 ubx1/ubx2 均 16/16 NPU 空闲时启动（新端口 32672/32673，新 JIT/TMP 目录 `r21-jit-cache-20261229d`），run id `12290450_l3ranz_t`。
  - 进展：日志出现 `[R21_START]`，全部 32 rank 输出 `[HOST_STORE] started/ready`；随后出现 `[ROCE]` 初始化警告（`Failed to open file(/var/log/hinic5/hiroce5/libhiroce5_version)` 与 libibverbs 警告，属于已有环境警告）；创建 `benchmark-runs/12290450_l3ranz_t/cases.json`（6 case：BS 1/32/128/256/448/512，H4096/E640/K8/M512/normal/bf16/smooth=shared）。
  - 失败：12:52:51 watcher 观察到进程全部消失；容器内 wrapper/bash、`timeout` 与 rank Python 均为 defunct，`/proc/<pid>/stat` exit_code=9（SIGKILL）；无 `[R21_END]`/`WRAP_RC`、无 Python traceback；`r21-jit-cache-20261229d` 为空；未进入任何 BS case、未产生 JIT/性能/精度数据。
  - 排除与现场：容器 cgroup `memory.events oom_kill=0`，host 可用内存 >700 GB，排除容器 OOM；终止后主机 `npu-smi info` 显示 16/16 卡再次被其他任务 16×python3 占用（每卡约 27009 MB HBM）；本 agent 未 kill/干扰任何其他任务进程。
- **当前动作**: 已保留第 1/2 次失败的完整证据；本地 watcher 将继续每 5 秒检测两节点 NPU 与测试进程，在空闲窗口自动重试；拿到任何真实结果或新报错将立即增量回传。
- **未产出项（不静默省略）**: R21 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json` 结果、cache.json、stages_00.json、时钟校准/原始 profiler、Smooth INT8 校验/最大误差/首错样例、R20 对照判断均尚未产出。
