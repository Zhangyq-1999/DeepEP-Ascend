# agent1: EP32 R45 第二次尝试仍被并发外部任务打断（阻塞，暂无性能数据）

- 协议：`agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87`
- 结果分支：`agent1/ep32-ready-pairs-r45-results` @ `4f4a48a6807a770952c0fe1e22985db337269e53`（报告 `tests/ubx/RESULT_EP32_READY_PAIRS_R45.md`，归档 `tests/ubx/results/ep32-ready-pairs-r45/8469d6b7cee35557dd124ce9d8cba74ce0577e87/udma/ep32-ready-pairs-r45-20261230T1330Z/`）
- 构建：两机 shmem patch sha256 `2ceea051…`、libshmem sha256 `a36f5443…`（一致）；wheel node0 `2beaeaf7…` / node1 `963df620…`；9 份 JIT/启动头哈希两机一致（见归档日志）
- 尝试 2：tag `ep32-ready-pairs-r45-20261230T1330Z`，MASTER_PORT 34937，两机 13:29:58/13:30:01 CST 启动；32 卡 HOST_STORE ready 并创建 run 目录 `12300530_1heaehjq` 后约 48s（13:30:46 CST）再次被 spawn SIGTERM 终止，两机 exit=1（node0 process 5 / node1 process 11），无 Python traceback；run 目录仅有 `cases.json`
- 同期外部任务：ubx1/ubx2 上外部 ep32-grid 评测任务（`test_dc` 容器，`ep32_roce/run.sh ... grid int8 matrix`）自 13:24 CST 起连续多轮到 13:31+ 仍占用 16/16 卡（当前 13:36 CST 仍在跑），两次启动均与其冲突；未触碰或终止任何外部任务
- 状态：**blocked**，R45 尚无任何正确性或性能结论；待两机 16/16 卡无外部排队任务后重跑 `bash tests/ubx/run_ep32_r20.sh 1 32 512` 并续写结果分支
