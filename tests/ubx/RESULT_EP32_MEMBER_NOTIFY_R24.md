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
