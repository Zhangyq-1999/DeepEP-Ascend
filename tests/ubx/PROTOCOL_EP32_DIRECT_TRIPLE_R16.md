# EP32 Direct Triple R16

## 目标

修复 R15 的运行时 JIT 编译错误后，重新验证 EP32 Direct Triple 的平面发送路径。R15 的设备测试尚未启动，因为 `ReturnDirectFlatRow` 使用了不匹配的 `DataCopyPad` 扩展参数。R16 只修正这个编译问题，保留 R15 的功能改动，不叠加未经验证的调度或规约优化。

## 代码与结果位置

- 代码分支：`agent1/ep32-direct-triple-r16`
- 修复提交：`44e005e`
- 相关路径：`csrc/ubx/kernels/combine_server_dedup_kernel.h`
- 结果分支：`agent1/ep32-direct-triple-r16-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R16.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r16/`

## 修复内容

R15 的新增平面路径把 `DataCopyPad` 的扩展参数写成了五个字段，bisheng 在 `combine.check.0` JIT 阶段无法匹配接口。R16 改为与同文件已验证路径一致的四字段扩展参数。

除此之外保持 R15 的行为：

- EP32 `dedup=false` 时直接按 `destination_index[row] = [source_rank, source_token, topk_slot]` 分发。
- 每个发送核处理 `row = core + n * sendCores`。
- 复用原有 payload packing、URMA/RoCE/MTE 发送、flags 和 Quiet 生命周期。
- EP16 及 legacy server-dedup 路径不改变。
- 不引入 pair8_plan、D2H、额外公开接口、全核 barrier 或重复拷贝。

## 构建与缓存

- 从 `44e005e` clean build 两节点。
- 清理 `EP_JIT_CACHE_DIR`、`DJ_JIT_CACHE_DIR` 和临时目录，禁止复用 R15 JIT。
- 回传 wheel、`libdeepep_kernels.so`、`_C.so`、`libshmem.so`、改动头文件及 Dispatch/Combine JIT sha256。
- 回传 `combine_put` JIT 编译是否通过，必要时附关键反汇编 PC。

## 测试口径

EP32 双机各 16 rank，共 32 rank。

- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine，RDMA backend，normal route
- 一次初始化后连续运行 BS `1, 32, 128, 256, 448, 512`
- L2 用无关数据刷新后只回填有效专家激活
- 64 KiB NOP 清 ICache
- 时钟对齐
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- warmup 5，运行 10，取后 5 轮全 rank 均值
- `do_cpu_sync=0`，不增加 H2D/D2H、HCCL、Gloo 或额外 barrier

## BS1 门禁

先运行 BS1，确认：

1. 32 rank 的 Dispatch check 通过。
2. `combine.check.0` 返回，不出现 JIT 编译错误、hang、Trap、vector timeout、MTE 或 SQ 错误。
3. Direct Triple 行身份仍为 `[source_rank, source_token, topk_slot]`。
4. source mask、source weights、输出精度正确。
5. 发送字节、flags 和接收端规约能完成闭环。

BS1 失败时停止后续 BS，保留每 rank progress、设备错误、JIT hash、PC 和编译日志。

## 其余 BS 与 profiling

BS1 通过后继续 BS32/128/256/448/512，并回传 clean 和 stage profile：

- clean Combine、端到端时间、最快/最慢 rank、spread
- FM、Clos、RoCE 首末 WQE 提交与到达
- DIRECT 到齐、最终规约结束
- 实际字节数和有效带宽
- mask、空路由、重复 TopK、满容量、不等长
- 连续多轮回放、SQ/收件区回绕
- L2/ICache 刷新与激活预取耗时分列

如果 BS1 通过但任一大 BS 出现性能回退，先回传阶段打点和发送/接收字节，不要直接改变分段或分组策略。
