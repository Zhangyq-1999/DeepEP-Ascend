# EP32 Direct Triple R10 Combine hang 修复验收协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 代码提交 `90c1896`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R10.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-r10/`

必须从 `90c1896` clean build，清理 JIT/kernel 缓存，回传 Dispatch 和 Combine JIT kernel sha256。不得复用 R9 或更早 kernel。

## 修复内容

R9 证明低延迟 Combine 的 `enableDedup=false` 直接聚合路径在 BS1 会等待永远不会出现的完整 K 组收件标记。R10 恢复低延迟 Combine 的已验证 server-dedup 聚合路径，同时保持 EP32 Direct Triple 的行语义。

- world32 仍不生成或读取 `pair8_plan`
- destination_index、send_counts、source_mask、source_weights 仍是 Direct Triple 的路由元数据
- world32 handle 在创建时把 `token_type` 初始化为全 `Direct=1`，设备端不再逐行写 token_type
- Combine 使用已有 dedup 聚合和按 token 的 source mask/row table 选择，不进入 R9 的 direct M6 路径
- EP16 world16 逻辑不变

初始化 token_type 只发生在 handle 分配阶段，不是 Combine kernel 内的额外同步或重复拷贝。

## 环境与分阶段运行

一次初始化建立 Dispatch/Combine ACL Graph，先只运行 BS1，BS1 通过后再跑全量。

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

两台机器确认每张 NPU 只有一个本轮进程，每条 SHMEM session 只由本轮使用。若 JIT kernel 未变化或仍加载 R9，先停止并回传构建日志。

## BS1 放行条件

- Dispatch destination_index、source_mask、send_counts、source_weights 检查通过
- `token_type[:valid_rows]` 为 1
- Combine check.0 返回并精度通过
- 无设备异常、MTE 非原子对齐错误、vector timeout 或 SQ 回绕错误

BS1 通过后继续 BS32、128、256、448、512。BS1 失败时停止，不继续占用整机。

## 回传内容

每个 BS 回传 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢 rank、spread。stage profile 至少包含 FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、实际字节数和有效带宽。验证单轮、连续 graph replay、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕精度。
