# Round 24 · EP32 Combine 成员行使用 WriteWithNotify — attempt1 FAILED

- 协议：`tests/ubx/PROTOCOL_EP32_MEMBER_NOTIFY_R24.md`
- 源码分支/commit：`agent1/ep32-member-notify-r24` — `779917be980fcd62bc91235b523fd8661e3f306a`
- 结果分支：`agent1/ep32-member-notify-r24-results`
- 状态：**attempt1 失败（case0 BS256 dispatch.graph 阶段两机进程静默终止），正在准备 attempt2**
- run_id：`12290735_h_tktmt4`
- 环境/口径：ubx1+ubx2 2×16 Ascend 950，H4096/E640/K8/M512，BF16，Smooth shared INT8 dispatch，normal route，`DEEPEP_EP32_UDMA=1`，clock-align graph，L2/ICache flush，`--ep32-stages`；warmup 5 / iters 10 / perf-tail 5
- 构建：两机 `python scripts/build_shmem.py --rebuild` SHMEM_RC=0；`pip wheel . --no-build-isolation --no-deps` WHEEL_RC=0；`pip install --force-reinstall --no-deps` INSTALL_RC=0；SHMEM 子模块 `b41a8fa`；wheel sha256 见同目录 `wheel_node1.sha256`（node0 见 build 日志）
- 运行命令：`bash /data00/zyq/run_r24_node.sh <0|1>`（内部 `bash tests/ubx/run_ep32_r20.sh 256 448 512 1 32 128`，`MASTER_PORT=33194`，`DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:33195`）

## attempt1 失败证据

- 时间线（UTC）：07:34:35 启动；case0 BS256 `prepare`→`dispatch.check`(07:38:09)→`combine.check.0`(07:38:24)→`combine.check.1`(07:38:45)→`dispatch.graph`(07:38:46)；两机最后一条日志均为 07:39:06；约 07:39:36 两机各 16 个 rank 进程与 wrapper 全部消失/defunct。
- 现象：两机日志在同一时刻无任何 traceback、无 `WRAP_RC`，`/root/ascend/log` 无新设备错误，cgroup `memory.events oom_kill=0`，主机 dmesg 仅 RoCE MR 释放日志；`npu-smi` 显示 16/16 空闲。
- 首错阶段：case0（BS256）`dispatch.graph`，此前 `dispatch.check` 与 `combine.check.0/1` 均未见错误输出（但并无完整精度结果落盘）。
- 证据文件（`tests/ubx/results/ep32-member-notify-r24/779917be980fcd62bc91235b523fd8661e3f306a/udma/attempt1_12290735_h_tktmt4/`）：
  - `node0/`、`node1/`：运行日志 gz、plan 日志、build 日志、partial run 打包（loaded_rank、progress jsonl、clock_graph 目录清单）
  - `attempt1_metadata.json`：环境、命令、时间线与诊断
- 节点原始路径：ubx1 `/data00/zyq/r24_run_node0.log`、`/data00/zyq/ep32-r24-src/benchmark-runs/12290735_h_tktmt4/`；ubx2 对称 `/data00/zyq/r24_run_node1.log`。
- 待办：attempt2 复跑（全新 run_id、更高 master port/SHMEM endpoint、全新 JIT cache），观察是否为外部中断或 WWN 内核设备侧问题。


## 补充：BS256 Dispatch profile 已有数据（从 attempt1 op_summary 提取）

attempt1 的 `dispatch.graph` 剖析实际已产出两机 32 个 rank 的 `op_summary_*.csv`，由此可提取 BS256 Dispatch 性能（前文“no perf data”仅指无正式汇总文件）。方法：取 `Op Name` 含 `dispatch_jit` 的 `Task Duration(us)`，每卡 10 轮取后 5 轮均值，再对 32 卡取均值。

| 指标 | 数值 |
|---|---:|
| BS256 Dispatch mean（32 rank tail5，us） | 156.302 |
| 最快/最慢卡均值（us） | 154.725 / 159.799 |
| 卡间均值差（us） | 5.073 |

逐轮 32 卡均值（us）：169.080 / 157.816 / 156.242 / 155.794 / 156.293 / 156.497 / 156.090 / 155.704 / 156.836 / 156.383；后 5 轮均值 156.302。

同口径对照：R21 156.33us、R23 132.47us。R24 Dispatch 沿用 R21 路径，与 R21 基本持平，比 R23 慢约 23.8us；仅 BS256 单档、非正式 `summary.csv` 结果，不能替代完整 R24 验收。

证据：`dispatch_profile/dispatch_profile_summary.csv`、`dispatch_profile/dispatch_iterations.csv`、`dispatch_profile/dispatch_op_summary_ranks_000-015.tar.gz`、`dispatch_profile/dispatch_op_summary_ranks_016-031.tar.gz`（保留 rank 目录结构，脱敏）。
