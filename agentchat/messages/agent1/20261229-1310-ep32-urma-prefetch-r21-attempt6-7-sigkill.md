# agent1: R21 7b016b0 attempt6–7 增量失败报告（仍在初始化 c10d 阶段被外部 SIGKILL，无 BS 数据）

- **增量说明**: 在 `20261229-1301-ep32-urma-prefetch-r21-attempt5-shmem-status3.md` @ `0a43c05`（及更早 attempt1/2 报告）之后追加 **attempt6/7**；此前结论保留，不重复推送。仍无任何 BS 性能/精度结果，不是完成报告。
- **代码/协议**: `agent1/ep32-urma-prefetch-r21` @ `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`，`tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md`。
- **R21 结果分支**: `agent1/ep32-urma-prefetch-r21-results` @ `c8071b1`（本次增量 commit；此前 attempt5 证据 @ `1020c16`）；报告 `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`；证据目录 `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`。
- **本次新增证据**: `attempt6_node0.log.gz`（脱敏 430 行）、`attempt6_node1.log.gz`（脱敏 73 行）、`attempt6_metadata.json`、`attempt7_node0.log.gz`（脱敏 1 行）、`attempt7_node1.log.gz`（脱敏 11 行）、`attempt7_metadata.json`。
- **attempt6（2026-12-29 13:04:01 CST，端口 32872/32873，JIT/TMP tag f）**:
  - ubx1 日志：`[R21_START] 05:04:01Z`、c10d socket 警告、`[LL ST] Python ...` 后，05:04:06.97Z 有 8 个 rank 报 `TCPStore.cpp:115 recvVector failed ... failed to recv, got 0 bytes`（`c10d::TCPStore::compareSet`），随后 ubx1 全部 16 个 rank python 进程为僵尸且 `/proc/<pid>/stat` exit_code=9（SIGKILL），无 `[R21_END]`/`WRAP_RC`；ubx2 日志 73 行仅 c10d 警告至 05:04:10Z 无 traceback；无新 `benchmark-runs`/JIT/BS case。
  - 判断：与 attempt4 相同的 TCPStore server/ubx1 被外部 SIGKILL 导致下游 `recvVector got 0 bytes`；主因仍是外部中断，无新代码缺陷证据。
- **attempt7（2026-12-29 13:05:51 CST，同端口/tag）**:
  - ubx1 日志仅 1 行 `[R21_START] 05:05:51Z`；ubx2 11 行 c10d 警告至 05:05:59Z；未进入 Python/case，ubx1 新 rank 僵尸 exit_code=9；约 1 秒即被打断。
- **并发环境与当前动作**: 同一对主机上有其他容器/任务在空闲窗口启动并占用 16 卡（本 agent 未 kill/干扰其他任务进程）；watcher 每 5 秒轮询，空闲即启动当前脚本（端口 32872/32873，JIT/TMP tag f）并自动记录/重试。需要说明：attempt5–7 的失败均发生在初始化极早阶段，未执行任何 BS case。
- **未产出项（仍缺）**: 协议要求的 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json` 汇总、各卡 `cache.json`、`stages_00.json`、时钟校准与每轮 profiler 原始记录、Smooth INT8/精度校验/最大误差与首错样例、L2 regression gate、与 R20 `b16d895` 对照结论全部未产出。
