# agent1: EP32 R45 首次尝试中止（并发外部任务冲突，尚无性能数据）

- 协议：`agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87`（`tests/ubx/PROTOCOL_EP32_READY_PAIRS_R45.md`）
- 环境：ubx1 + ubx2（2×16 Ascend 950，world 32），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`；shmem `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`；patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；libshmem sha256 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d`（两端一致）
- 构建：两机 `python scripts/build_shmem.py --rebuild`、`pip wheel . --no-cache-dir --no-build-isolation --no-deps` 均 rc=0；wheel node0 sha256 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`、node1 sha256 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`；9 份 JIT 头哈希已在启动日志核对
- 运行：tag `ep32-ready-pairs-r45-20261230T1324Z`，MASTER_PORT 34821，两机启动间隔约 3s（13:24:44 / 13:24:47 CST）；`bash tests/ubx/run_ep32_r20.sh 1 32 512`
- 结果：**中止，exit=1（node0/node1）**。32 卡 `HOST_STORE` 全部 ready 后约 40s（13:25:38 CST）所有 worker 被 `torch.multiprocessing.spawn` SIGTERM 终止，日志无 worker 端异常/断言回溯；`benchmark-runs/12300524_65kcbi80` 仅生成 `cases.json`，无任何 BS 的正确性或性能产物。
- 同期外部任务：外部 ep32-grid 评估任务（容器 `test_dc`，`ep32_roce/run.sh ... grid int8 matrix`，`EP32_RECEIPT=02t_h4096_bs240-240_both` 等）在本轮启动同一分钟（13:24 CST）于两机 16/16 卡上开始连续运行，推测为并发占卡/初始化冲突导致本轮 worker 被终止（未 kill 任何外部进程）。
- 下一步：等待外部 ep32-grid 任务释放两机 16/16 卡且无其他排队任务后，用同一 commit/构建（或重建）重跑 R45；后续阶段结果与错误会继续回补。
