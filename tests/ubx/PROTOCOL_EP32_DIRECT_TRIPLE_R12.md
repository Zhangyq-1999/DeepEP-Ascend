# EP32 Direct Triple R12

## 目标

修复 R11 的 Combine JIT 路径选择错误。EP32 RDMA 的 Dispatch 已使用 direct triple 契约，Combine 必须保持 `dedup=false`，不能因 `numMaxTokensPerRank=512` 自动进入旧的 FirstHop/Terminal server-dedup 路径。

本轮只验证该修复，不改变 EP32 的通信拓扑、WQE、分组、压缩或规约实现。

## 代码与结果位置

- 代码分支：`agent1/ep32-latest-ep16-migrate`
- 修复提交：`29b9769`
- 本协议文件：`tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R12.md`
- 结果分支：`agent1/ep32-latest-ep16-migrate-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R12.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r12/`

## 关键改动

`csrc/ubx/kernels/combine_entry.h` 现在与 `csrc/ops/low_latency.cpp` 保持相同的选路条件：

```cpp
const bool ep32_direct = args->rankSize == 32U;
const bool dedup = !ep32_direct &&
                   deep_ep::EpServerDedupEnabled(td->numMaxTokensPerRank,
                                                 args->rankSize, true);
```

因此 EP32 Direct Triple 不会执行成员推送、FirstHop/Terminal 解析或旧 dedup 等待。EP16 和非 EP32 路径的 dedup 选择保持不变。

## 环境和构建

- EP32，双机各 16 rank，共 32 rank
- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine
- `--backend rdma --smooth shared --route normal`
- 使用 `29b9769` 全量 clean build
- 删除并重新设置唯一 JIT 缓存目录，禁止复用 R11 的 `combine_put` kernel
- 两节点安装包、`libdeepep_kernels.so`、JIT `dispatch` 和 `combine_put` 的 sha256 都要回传

## 固定测试口径

一次初始化后连续跑完以下 BS，不要每个 BS 重新初始化：

`1, 32, 128, 256, 448, 512`

每个 BS：

- L2 用无关数据刷新，再只将有效专家激活预取回 L2
- 64 KiB NOP 清 ICache
- 时钟对齐
- StaticKernel 开启
- ACL Graph 开启
- SuperKernel 关闭
- warmup 5 次，运行 10 次，取后 5 次全 rank 均值
- L2、ICache、输入回填和时钟对齐均计入统一测试流程，但单独报告 clean Combine kernel 时间
- 保持 `do_cpu_sync=0`，不新增 H2D/D2H、HCCL、Gloo 或额外 barrier

## BS1 门禁

先只运行 BS1，确认以下条件后再继续其余 BS：

1. `dispatch.check` 32 rank 全部通过
2. `combine.check.0` 返回，不得出现 hang、vector timeout、MTE/SQ 错误
3. 精度与参考输出一致
4. `destination_index` 每行仍为 `[source_rank, source_token, topk_slot]`
5. Direct Triple 路径不读取或要求 `pair8_plan`、FirstHop、Terminal 元数据

如果 BS1 失败，停止后续 BS，并保留完整日志、设备错误、JIT hash 和每 rank progress。

## 其余 BS 与功能验收

BS1 通过后继续 BS32/128/256/448/512，并验证：

- Direct Triple 行身份和 source mask
- source weights 与输入 gate bits 一致
- normal 路由精度
- 空路由、mask、重复 TopK、满容量
- 连续多轮 Dispatch → Combine 回放及 SQ/收件区回绕
- 不等长 BS 的现有兼容性

## 必须回传的 profiling

同时回传 clean 和 stage profile：

- Dispatch/Combine 启动和结束时间
- FM、Clos、RoCE 首个/最后一个 WQE 提交与接收时间
- 成员到齐、局部规约、小计回传、DIRECT 到齐、最终规约结束
- 每个阶段实际字节数和有效带宽
- 最慢 rank、最快 rank、spread
- JIT 编译是否命中旧缓存
- 每个 BS 的精度和功能结果

R11 的挂起根因是 JIT CombinePut 错误启用 dedup。R12 重点确认修复后 BS1 能通过，并且其余 BS 不再进入旧 FirstHop/Terminal 等待。
