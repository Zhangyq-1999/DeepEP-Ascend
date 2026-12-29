# EP32 Direct Triple R15

## 目标

修复 R14 仍然存在的 BS1 vector timeout。R13/R14 均已确认 tilingKey=8，R14 还确认首次 preload 等待移除后，设备仍卡在旧 Direct Triple 的向量化 `GatherMask/ServerDedupRankMask` 路由筛选路径。

R15 对 EP32 `dedup=false` 的发送阶段采用平面行分发：每个发送核按 `row = core + n * sendCores` 直接读取 `[source_rank, source_token, topk_slot]` 三元组，复用现有 payload packing、URMA/RoCE/MTE 发送和完成标记。接收端 flags、最终规约、精度和输出布局保持不变。EP16 与 legacy server-dedup 路径不改变。

## 代码与结果位置

- 代码分支：`agent1/ep32-latest-ep16-migrate`
- 修复提交：`d8ea635`
- 本协议文件：`tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R15.md`
- 结果分支：`agent1/ep32-latest-ep16-migrate-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R15.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r15/`

## 关键改动

EP32 Direct Triple 不再进入 `PrepareDirectRows -> ServerDedupRankMask -> GatherMask`。发送核直接：

1. 从 `destination_index[row]` 读取 source/token/topk
2. 读取并打包专家行
3. 使用原有 `SendReturnPacket` 发送到 source
4. 保持原有 packet flags、TransferBatch、SQ 和 Quiet 生命周期

只有 `enableDedup_ == false` 的 EP32 Direct Triple 走该分支。EP16 和非 EP32 的 dedup 路径仍使用原实现。

## 构建与缓存

- 从 `d8ea635` 两节点 clean build
- 清理 `EP_JIT_CACHE_DIR`、`DJ_JIT_CACHE_DIR` 和临时目录，禁止复用 R14 JIT
- 回传 wheel、`libdeepep_kernels.so`、`_C.so`、`libshmem.so`、改动头文件及 JIT dispatch/combine_put sha256
- 回传 JIT 反汇编中 Direct Triple 发送路径的关键 PC，确认不再走旧 vector rank-mask 选择

## 测试口径

EP32 双机各 16 rank，共 32 rank。

- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine，RDMA backend，normal route
- 一次初始化后连续运行 BS `1, 32, 128, 256, 448, 512`
- L2 无关数据刷新后只回填有效专家激活
- 64 KiB NOP 清 ICache
- 时钟对齐
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- warmup 5，运行 10，取后 5 轮全 rank 均值
- `do_cpu_sync=0`，不增加 H2D/D2H、HCCL、Gloo 或额外 barrier

## BS1 门禁

先运行 BS1，确认：

1. 32 rank 的 Dispatch check 通过
2. Combine check.0 返回，不出现 hang、Trap、vector timeout 或 MTE/SQ 错误
3. Direct Triple 行身份仍为 `[source_rank, source_token, topk_slot]`
4. source mask、source weights、输出精度正确
5. 发送字节、flags 和接收端规约能完成闭环

BS1 失败时停止后续 BS，保留每 rank progress、设备错误、JIT hash、PC 和反汇编窗口。

## 其余 BS 与 profiling

BS1 通过后继续 BS32/128/256/448/512，并回传 clean 和 stage profile：

- clean Combine、端到端时间、最快/最慢 rank、spread
- FM、Clos、RoCE 首末 WQE 提交与到达
- DIRECT 到齐、最终规约结束
- 实际字节数和有效带宽
- mask、空路由、重复 TopK、满容量、不等长
- 连续多轮回放、SQ/收件区回绕
- L2/ICache 刷新与激活预取耗时分列
