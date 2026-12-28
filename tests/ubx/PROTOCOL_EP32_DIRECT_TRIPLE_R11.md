# EP32 Direct Triple R11 JIT Combine 聚合验收协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 代码提交 `15d6dfa`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R11.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-r11/`

必须从 `15d6dfa` clean build，清理 JIT/kernel 缓存并回传新 `combine_put` JIT kernel sha256。

## 修复内容

R9/R10 证明 JIT `CombinePut` 的 direct M6 聚合路径在 BS1 会一直等待收件标记。R11 暂时恢复 JIT CombinePut 已验证的 server-dedup 聚合分支，配合 world32 handle 创建阶段预置的全 Direct=1 token_type 表。

- Direct Triple destination_index、send_counts、source_mask、source_weights 保持不变
- 不生成、不读取 `pair8_plan`
- token_type 只作为 Direct=1 行选择表，不使用 FirstHop/Terminal 语义
- 不增加额外 WQE、D2H、Host 动态选路、全核 barrier 或重复 payload 拷贝
- EP16 world16 路径保持原样

这是 R10 挂起后的正确性恢复实验。性能结论必须等待 BS1 通过后再判断。

## 运行条件

一次初始化建立两机 32 rank 的 Dispatch/Combine ACL Graph，先只运行 BS1。BS1 通过后再运行 BS32、128、256、448、512。

- Shared Smooth INT8 Dispatch，BF16 Combine
- H4096、E640、K8、normal 均衡路由
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- 每轮冲刷 L2，再将有效专家激活预取回 L2
- 64 KiB NOP 清 ICache
- 时钟同步拉齐 32 rank
- warmup 5，正式 10 轮，取后 5 轮全 rank 均值
- 同时采集 clean 和 stage profile
- 每张 NPU 只有一个本轮进程，每条 SHMEM session 只由本轮使用

## BS1 放行条件

- Dispatch metadata 和 Direct=1 token_type 检查通过
- Combine check.0 返回并精度通过
- 无设备异常、MTE 非原子对齐错误、vector timeout、TCPStore 等待超时或 SQ 回绕错误

BS1 失败时停止，回传完整构建哈希、JIT kernel 哈希、首个阻塞阶段和设备日志，不继续占用整机。

## 回传内容

BS1 及后续 BS 回传 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢 rank、spread。stage profile 至少包含 FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、实际字节数和有效带宽。验证单轮、连续 graph replay、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕精度。
