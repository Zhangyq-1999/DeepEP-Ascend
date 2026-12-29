# EP32 Direct Triple R17

## 目标

在 R16 已通过 `combine.check.0`、`combine.check.1` 和 `combine_put` JIT 编译的基础上，重跑 EP32 Direct Triple 全流程。R16 未进入性能阶段，原因是测试 harness 的 graph clock calibration 有 7 个 rank 得到 0/64 有效采样，其余 rank 在同一校准阶段等待。R17 不修改算子代码，只更换时钟对齐模式，避免将 harness 校准失败误判为算子故障。

## 代码与结果位置

- 代码分支：`agent1/ep32-direct-triple-r17`
- 算子代码基线：`44e005e`
- 本协议提交：本分支最新提交
- 结果分支：`agent1/ep32-direct-triple-r17-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R17.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r17/`

R17 不新增算子逻辑，不回退 R16 的 `DataCopyPad` 修复。EP32 `dedup=false` 继续使用 R15 的平面 Direct Triple 发送，EP16 和 legacy server-dedup 路径不变。

## 时钟与测试设置

保持 ACL Graph、StaticKernel、L2/ICache 口径和设备精度校验不变。使用 stream clock alignment 代替 R16 的 graph clock calibration：

- 保留 `--clock-align`
- 使用 `--clock-align-mode stream`
- `--do-cpu-sync 0`
- 不增加 HCCL、Gloo、D2H 或额外 barrier
- 每轮仍在同一 device stream 上排队时钟等待和被测算子

该调整只影响测试 harness 的对齐方式，不改变 Combine kernel、Dispatch kernel、发送顺序、SQ、flags 或规约逻辑。

## 构建与缓存

- 从代码分支最新提交 clean build 两节点。
- 清理 `EP_JIT_CACHE_DIR`、`DJ_JIT_CACHE_DIR` 和临时目录，禁止复用 R16 JIT。
- 回传 wheel、`libdeepep_kernels.so`、`_C.so`、`libshmem.so`、改动头文件以及 Dispatch/Combine JIT sha256。
- 确认 `combine_put` JIT 编译成功后再进入性能阶段。

## 测试口径

EP32 双机各 16 rank，共 32 rank。

- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine，RDMA backend，normal route
- 一次初始化后连续运行 BS `1, 32, 128, 256, 448, 512`
- L2 用无关数据刷新后只回填有效专家激活
- 64 KiB NOP 清 ICache
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- warmup 5，运行 10，取后 5 轮全 rank 均值

先运行 BS1 门禁。BS1 通过后在同一初始化和同一进程中继续 BS32/128/256/448/512，不要为每个 BS 重建通信资源。

## BS1 门禁

必须确认：

1. 32 rank 的 Dispatch check 通过。
2. `combine.check.0` 和 `combine.check.1` 返回。
3. `combine_put` JIT 无编译错误，且无 hang、Trap、vector timeout、MTE 或 SQ 错误。
4. Direct Triple 行身份为 `[source_rank, source_token, topk_slot]`。
5. source mask、source weights、输出精度正确。
6. flags、发送和接收规约完成闭环。

BS1 失败时停止后续 BS，回传每 rank progress、设备错误、JIT hash、时钟对齐模式和完整编译日志。

## Profiling 回传

BS1 通过后继续 BS32/128/256/448/512，并同时回传 clean 和 stage profile：

- Combine kernel、端到端时间、最快/最慢 rank、spread
- FM、Clos、RoCE 首末 WQE 提交与到达
- DIRECT 到齐、最终规约结束
- 实际发送字节和有效带宽
- L2 刷新、激活预取、ICache 清理、stream clock alignment 各自耗时
- mask、空路由、重复 TopK、满容量、不等长
- 连续多轮回放、SQ/收件区回绕

如果性能阶段通过但 spread 异常，先回传阶段打点和时钟对齐记录，不修改算子分段或分组策略。
