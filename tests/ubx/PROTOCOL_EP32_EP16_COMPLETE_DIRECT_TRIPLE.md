# EP32 EP16 机内策略迁移与跨机 Direct Triple 验收

## 代码与结果分支

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 本轮代码提交 `debe145`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传报告 `tests/ubx/RESULT_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md`
- 结果目录 `tests/ubx/results/ep32-latest-ep16-migrate/`

请从代码提交 `0bd3837` 开始测试，不要复用 `ffd580f` 及更早版本的挂起结果。

## 本轮代码内容

EP32 复用当前 EP16 已验证的机内调度基础，包括 2×8 物理组、发送顺序轮转、独立接收任务分工和三元组行语义。跨机层单独使用 Direct Triple，机内保持 FM/Clos 传输，Combine 不启用 EP16 的机内 RDMA 分流。

EP32 的 Dispatch 和 Combine 统一使用

- `destination_index[row] = [source_rank, source_token, topk_slot]`
- `send_counts`
- `num_tokens_per_rank`
- 原始 TopK ID 和 FP32 权重

world32 显式关闭旧的 FirstHop/Terminal server-dedup 元数据路径。Direct Triple 仍发布每 token 的 `source_mask`，供 handle 校验和后续 Combine 使用。非 dedup sender 直接从原始 route 构造该位图，masked slot 不置位。接收端同时将 direct packet 的 `Direct=1` 类型字回填到 `token_type`，并通过设备端标量 GM store 写入固定的 `Direct=1` 常量，避免 token 行偏移触发 MTE 非原子对齐限制和 header 读取依赖。不得要求 `pair8_plan`，不得复制 Pair8 计划，不增加 D2H、Host 动态选路、额外公开接口或全核同步。

同卡行直接走机内 PUT，跨机行直接回源 rank 的现有 8-QP RoCE 路径。EP16 world16 继续使用其专用 EP16 kernel，EP32 不复制 EP16 固定 16-rank、固定 8 波和固定 32 规约核的布局。

## 测试环境

一次初始化建立 Dispatch 和 Combine 的 ACL Graph，之后在同一会话内回放全部 BS，禁止每个 BS 重新初始化通信资源。

- EP32，两台机器，每台 16 rank
- Dispatch 使用 Shared Smooth INT8
- Combine 使用 BF16
- H4096、E640、K8
- normal 均衡路由
- BS 1、32、128、256、448、512
- StaticKernel 开启，SuperKernel 关闭
- ACL Graph 开启
- 每轮先用无关数据冲刷 L2，再只将本轮有效专家激活预取回 L2
- 执行 64 KiB NOP 清理 ICache
- 使用时钟同步拉齐 32 个 rank 后启动算子
- warmup 5 轮，正式运行 10 轮，取后 5 轮的全 rank 均值、最快和最慢 rank
- 验证 Dispatch、Combine 和 Dispatch→Combine 连跑精度

## 对照组

使用完全相同的 harness、路由、缓存和同步口径，对比上一版 EP32 2×8 实现。不得跨缓存模式、不同同步方式或不同输入分布比较。

## 必须回传的数据

### 性能

- 每个 BS 的 Dispatch、Combine、端到端时延
- 全 rank 均值、最快 rank、最慢 rank 和 spread
- 首个和最后一个 FM、Clos、RoCE WQE 提交时刻
- 首个和最后一个成员到达时刻
- 局部规约开始/结束、小计回传到齐、DIRECT 到齐、最终规约结束
- FM、Clos、RoCE 实际字节数和有效带宽，带宽区间从首个 WQE 提交到最后一次接收观测
- 发送核、局部规约核和最终规约核的空闲区间

### 正确性

- Dispatch→Combine 单轮精度
- 连续多轮 graph replay 精度
- BS1、BS32、BS128、BS256、BS448、BS512
- 空路由、mask、重复 TopK、容量边界和 SQ 多轮回绕
- 设备异常时回传 kernel 名称、首个异常 core、PC 和对应 BS

### 元数据检查

- 确认 world32 不读取或生成 `pair8_plan`
- 确认 world32 不触发旧 FirstHop/Terminal 校验
- 确认每个有效行的 `[source_rank, source_token, topk_slot]` 与输出身份一致
- 确认原始 FP32 权重和累加顺序保持不变

若 BS1 或 BS32 发生挂起，先只回传 admission、Dispatch check、Combine check.0 的日志和设备异常，不要继续占用整机跑完整 sweep。
