# EP32 Direct Triple R9 关闭旧 Dedup 路径验收协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 代码提交 `1e1cd93`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R9.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-r9/`

必须从 `1e1cd93` 构建，清理 JIT/kernel 缓存并回传新 JIT kernel sha256。不得复用 R8 及更早的 device kernel。

## 修复内容

R7/R8 证明 Dispatch 的 Direct Triple destination_index 正常，但 `token_type` 仍为 0。进一步检查发现低延迟 Combine 入口仍按默认 world16 规则启用旧 server-dedup，而 UBX 入口已经对 world32 关闭该路径。

R9 统一两条入口：

- world32 关闭 legacy FirstHop/Terminal dedup
- Combine 直接走 Direct Triple 的 source-token 聚合路径
- `destination_index=[source_rank, source_token, topk_slot]`、send_counts、source_mask、source_weights 是唯一有效元数据
- world32 不再消费或校验 token_type、relay_read_index 的旧 dedup 语义
- EP16 world16 继续保留原有 dedup/token_type 路径

本轮移除了 EP32 为填补旧 token_type 表增加的标量写入，不增加同步或数据拷贝。`pair8_plan`、D2H、Host 动态选路和 FirstHop/Terminal 校验均不得出现。

## 环境与运行

一次初始化建立 Dispatch/Combine 的 ACL Graph，先只跑 BS1，BS1 通过后再跑全量。

- EP32，两台机器，每机 16 rank
- Dispatch Shared Smooth INT8，Combine BF16
- H4096、E640、K8、normal 均衡路由
- BS `1, 32, 128, 256, 448, 512`
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- 每轮冲刷 L2，再将有效专家激活预取回 L2
- 64 KiB NOP 清 ICache
- 时钟同步拉齐 32 rank
- warmup 5，正式 10 轮，取后 5 轮全 rank 均值
- 同时采集 clean 和 stage profile

清理本机 JIT/kernel 缓存，使用唯一缓存目录。每张 NPU 只允许一个本轮进程，每条 SHMEM session 只允许本轮使用。

## BS1 放行条件

- Direct Triple destination_index 与输入 route 完全一致
- source_mask、send_counts、source_weights 检查通过
- Combine 不读取 token_type 触发旧 dedup 路径
- 无设备异常、MTE 非原子对齐错误、vector timeout 或 SQ 回绕错误

Direct Triple 不再要求 token_type=1。BS1 通过后运行 BS32、128、256、448、512。

## 回传内容

每个 BS 回传 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢 rank、spread。stage profile 至少包含 FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、实际字节数和有效带宽。验证单轮、连续 graph replay、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕精度。
