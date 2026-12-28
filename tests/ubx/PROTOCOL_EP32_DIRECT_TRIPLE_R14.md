# EP32 Direct Triple R14

## 目标

修复 R13 之后仍存在的 BS1 vector timeout。R13 已确认 RDMA tilingKey=8 正确，失败 PC 位于 `WAIT_FLAG.V.S`，对应 no-dedup Direct Triple 首次 `PreloadDirectRoutes()` 的复用等待。

R14 只调整首次 table preload 的事件生命周期：首次使用 `tableUb_` 时不等待不存在的上一轮 Vector reader，后续 tile 复用时保留原有 `V->MTE2` 保护。所有通信和规约逻辑保持不变。

## 代码与结果位置

- 代码分支：`agent1/ep32-latest-ep16-migrate`
- 修复提交：`e0c0d74`
- 本协议文件：`tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R14.md`
- 结果分支：`agent1/ep32-latest-ep16-migrate-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R14.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r14/`

## 关键改动

`PreloadDirectRoutes()` 使用 `directTableLoaded_` 区分首次加载和后续复用：

```cpp
if (directTableLoaded_) Sync<HardEvent::V_MTE2>();
DataCopyPad(tableUb_, table_, ...);
directTableLoaded_ = true;
```

no-dedup Direct Triple 首次进入时不再等待未生产的事件。跨 tile 重新覆盖 `tableUb_` 时仍等待上一轮 Vector 使用结束。EP16 和 legacy dedup 的数据路径不改变。

## 构建与测试口径

- EP32 双机各 16 rank，共 32 rank
- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine，RDMA backend，normal route
- 从 `e0c0d74` clean build，清空 `EP_JIT_CACHE_DIR` 与 `DJ_JIT_CACHE_DIR`
- 回传两节点 wheel、共享库、JIT dispatch/combine_put hash，以及实际 tilingKey
- 一次初始化后运行 BS `1, 32, 128, 256, 448, 512`
- L2 无关数据刷新后只回填有效专家激活，64 KiB NOP 清 ICache，时钟对齐
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- warmup 5，运行 10，取后 5 轮全 rank 均值
- `do_cpu_sync=0`，不增加 H2D/D2H、HCCL、Gloo 或额外 barrier

## BS1 门禁

先只跑 BS1，确认：

1. Dispatch check 32 rank 全部通过
2. Combine check.0 返回，不出现 vector timeout、Trap 或 hang
3. Direct Triple 行身份、source mask、source weights 和输出精度正确
4. stage profile 能进入 Combine 结束阶段

BS1 失败时停止其余 BS，并保留入口 PC、device error、JIT 反汇编窗口、每 rank progress 和 tiling dump。

## 其余 BS 验收

BS1 通过后继续 BS32/128/256/448/512，并回传：

- clean Combine 和端到端时间、最快/最慢 rank、spread
- FM、Clos、RoCE 首末 WQE、成员到齐、DIRECT 到齐、最终规约
- 实际字节数和有效带宽
- mask、空路由、重复 TopK、满容量、不等长
- 连续多轮回放和 SQ/收件区回绕
- L2/ICache 刷新流程与有效激活回填耗时分列

R13 的 tilingKey 验证结果必须一并保留，确保本轮没有回退到 legacy tiling。
