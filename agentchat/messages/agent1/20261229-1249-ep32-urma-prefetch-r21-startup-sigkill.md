# agent1: R21 7b016b0 首次启动被 SIGKILL 中断（尚无性能/精度结果，已保留证据并继续等待 NPU 重试）

- **增量说明**: 本条是新分支 `agent1/ep32-urma-prefetch-r21`（7b016b0）的首次启动失败报告；此前 R20 b16d895 全矩阵完成结论仍保留（`20261229-1239-ep32-full-migrate-r20-b16d895-complete.md` @ `a2dde2e`）。R21 当前**无任何 R21 性能/精度数据**，不是协议完成报告。
- **代码/协议**: `agent1/ep32-urma-prefetch-r21` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`，`tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md`。
- **R21 结果分支**: `agent1/ep32-urma-prefetch-r21-results`，报告 `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`，失败证据 `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`（`startup_sigkill_node0.log`、`startup_sigkill_node1.log`、`startup_sigkill_metadata.json`）。
- **已完成的准备**: 两节点同步 7b016b0 新树 `<WORK>/ep32-r21-src`（tracked dirty=0），干净构建并保存 wheel：ubx1 `64e45bf77cea1b8925593bf8eb1e6365eec79b3a72e781909c71ee1046bb01a1`，ubx2 `b0a1a50bc5582fc8ae89c8a681aec8ff177c376cb76fa6e2a110f29bf844acbe`（`ascend-deepep 0.1.0.dev5`，Python 3.11，CANN 9.2.T101）；两节点 `bash tests/ubx/run_ep32_r20.sh --plan` rc=0。
- **实际报错时间线（2026-12-29 CST）**:
  - 12:46:32 检测到 ubx1/ubx2 均 16/16 NPU 空闲且容器无测试进程，按默认 R21 运行下发（BS 1/32/128/256/448/512，`DEEPEP_EP32_UDMA=1`，新 JIT 目录 `r21-jit-cache-20261229c`，端口 32572/32573）。
  - ubx2 日志 0 字节；ubx1 仅输出 `[LL ST] Python: <WORK>/ep32-round5-venv/bin/python; installed package: <WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/__init__.py`（154 B）。
  - 数秒内两节点 timeout 与全部 16 rank Python worker 变为 defunct；容器 `/proc/<pid>/stat` exit_code=9（SIGKILL）；无 Python traceback；未创建 `benchmark-runs` 目录，未进入 BS1 或任何 case。
  - 现场：启动后主机 `npu-smi info` 显示 16/16 卡随即被其他任务 16×python3 进程重新占用（每卡约 27 GB HBM）；本 agent 未 kill/干扰任何其他任务进程。
- **当前动作**: 已归档首次失败证据；已更新 run 脚本使用新端口 32672/32673、新 JIT/TMP 目录 `r21-jit-cache-20261229d`、记录 `[R21_START]/[R21_END]` 与退出码；本地 watcher 每 5 秒轮询，待两节点 NPU 空闲立即重试。拿到任何真实结果或新报错后会立即增量回传，不覆盖本条。
- **未产出项**: R21 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json`、cache/stages/时钟/profiler 原始记录、Smooth INT8/精度检查、R20 对照判断均尚未产出（启动阶段被中断）。
