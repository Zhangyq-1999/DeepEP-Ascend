# RESULT EP32 · R45（ready-pairs）首次运行失败记录（阻塞，无性能数据）

- 协议分支：`agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87`（`tests/ubx/PROTOCOL_EP32_READY_PAIRS_R45.md`）
- 状态：**blocked / aborted**，未产出任何 BS 的正确性或性能数据；无 `summary.json` / `*_result.json`。
- 环境：ubx1 + ubx2（2×16 Ascend 950，world 32，EP32），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，磁盘缓存库 `libspot_cache_flush.so`。
- SHMEM：`release/v1.8.0` 子模块 @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`；`shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两端 `scripts/build_shmem.py --rebuild` rc=0，实际加载 `libshmem.so` sha256 均为 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d`（`node0` / `node1` 一致）。
- Wheel：`ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl`，`node0` sha256 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`，`node1` sha256 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`（两机构建 rc=0）。
- 启动时 9 份实际 JIT/启动头哈希（两机一致，见 `logs/r45_run_node*.log.gz`）：
  - `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` `1f380e484c4d1e34ad93f52a408f68504113370c60dcb6373b1e0d1af6ce8468`
  - `deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp` `c240c62b8b0f783b3935b56581c60f5cdc36fbc6db732d1201600734d491e3ee`
  - `deep_ep/include/deep_ep/comm/device_profile.hpp` `7d10d226c285464d182cb67e18a6f6982c2a9cf9e7c4db0cb55b6446f29f8169`
  - `deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp` `bd9d5bfdd1c14651492d9552f2d570ee77f3cae09463f7cd8cccd11710d02657`
  - `csrc/kernels/ep/dispatch.hpp` `098661e7707326fc9af7806549ff6af7a34e4830d099a6d2853bcc9e39527a6b`
  - `csrc/ubx/launch.hpp` `9a4aebd640d544e7e087273bb04eee33664979eaa8fdcddea473e5baa50c3815`
  - `csrc/ubx/kernels/combine_entry.h` `9fa055378fbece6d1b094e1a9199735e49399d84a018342d7d68f5d845b40964`
  - `csrc/ubx/kernels/combine_ep32.h` `d0adc2dd2b294562749b5a6309fa90523295a9db6703770e21711a58ea1e60dc`
  - `csrc/ubx/kernels/combine_ep32_codec.h` `520bdc22fd4f165b47193704419ed1be6e3a1fea3a0d1de63cd3b1110964471c`

## 运行尝试

### 尝试 1（tag `ep32-ready-pairs-r45-20261230T1324Z`，MASTER_PORT 34821）

- 两机 13:24:44 / 13:24:47 CST 启动 `bash tests/ubx/run_ep32_r20.sh 1 32 512`。
- 32 卡 `HOST_STORE` 全部 ready 后约 40s（13:25:38 CST），两机所有 worker 被 `torch.multiprocessing.spawn` 以 SIGTERM 终止，`R45 runner exit=1`（node0 process 2、node1 process 6）；日志无 worker 侧 Python 异常或断言回溯。
- `benchmark-runs/12300524_65kcbi80` 仅生成 `cases.json`，无任何 case 目录或性能数据（该次完整 stdout 日志已被尝试 2 重定向覆盖，仅保留退出码与 cases.json 记录）。
- 同期外部 ep32-grid 评测任务在两机 16/16 卡上于同一分钟开始连续运行，判定为并发占卡/初始化冲突；未触碰或终止任何外部进程。

### 尝试 2（tag `ep32-ready-pairs-r45-20261230T1330Z`，MASTER_PORT 34937）

- 两机 13:29:58 / 13:30:01 CST 启动（启动前 `npu-smi info` 16/16 空闲、无测试进程）。
- 32 卡 `HOST_STORE` ready、`[LL ST] run directory` 创建 `benchmark-runs/12300530_1heaehjq` 后约 48s（13:30:46 CST）再次被 `spawn` SIGTERM 终止，`R45 runner exit=1`（node0 process 5、node1 process 11）；无 Python traceback、无 coredump 输出。
- 该次 `benchmark-runs/12300530_1heaehjq` 同样仅有 `cases.json`，未进入任何 BS 的精度检查或性能采集。
- 外部 ep32-grid 任务在 13:31 又有新作业（`grid-05v_*`）运行；判定同样为并发占卡冲突，非本轮代码断言/精度/JIT 报错。
- 完整证据见归档 `logs/`、`run12300530_1heaehjq/`、`r45_*.sh` 与 `SHA256SUMS`。

## 结论与后续

- R45（commit `8469d6b`）已完成两机源码同步、SHMEM 重建与 wheel 构建（SHMEM/wheel/9 份头哈希均已核对一致），但两次启动均被并发外部 ep32-grid 任务打断，**无任何 R45 正确性或性能结论**。
- 未修改其他用户/容器任务，未杀任何外部进程。
- 待两机 16/16 卡在无外部排队任务的情况下持续空闲后，用同一 commit/构建重跑 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，并将结果续写入本分支与报告。
## 补充尝试（13:39 / 13:43 CST，同一 commit 与构建）

- 构建未变，两机复核一致：`src=8469d6b7cee35557dd124ce9d8cba74ce0577e87`，libshmem sha256 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d`（两机相同），wheel sha256 node0 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`、node1 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`，9/9 JIT 头文件哈希在每次启动时复核通过。
- 尝试 3（tag `ep32-ready-pairs-r45-20261230T1339Z`，MASTER_PORT 35153）：13:39:32/13:39:33 CST 启动，32 卡 `HOST_STORE` ready、SHMEM/NPU 上下文注册后，13:41:02 CST 两机 worker 被 `spawn` SIGTERM 终止（node0 process 6、node1 process 13），`benchmark-runs/12300540_9gsq050k` 未产出任何结果文件。外部 `ep32-grid` bench（容器 `test_dc`，receipt `grid-02v_h4096_bs240-240_both`）于 13:39:43 CST 同刻启动占满 16/16 卡。
- 尝试 4（tag `ep32-ready-pairs-r45-20261230T1344Z`，MASTER_PORT 35271）：13:43:40/13:43:42 CST 启动，13:44:31 CST 再次被 `spawn` SIGTERM 终止（node0 process 6、node1 process 11），`benchmark-runs/12300543_xanj9go4` 无结果文件。外部 `ep32-grid` 任务于 13:43:40 CST 启动。
- 四次尝试共同点：均在 32 卡 ready 后的初始化阶段被单卡 SIGTERM 打断，无 worker Python traceback；容器 `OOMKilled=false`、cgroup `oom_kill 0`；打断时刻均与外部 ep32-grid 作业开始/运行重合。启动前检查均为 16/16 空闲，但外部 launcher 在数秒内同时拉起，造成同卡并发。
- 期间未触碰或终止任何外部进程；R45 仍无任何正确性或性能结论，已暂停等待无外部排队任务的空闲窗口。
