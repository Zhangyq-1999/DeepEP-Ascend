# EP32 Direct Triple R13

## 目标

修复 R12 的 Combine 入口 tiling ABI 错配。R12 的 JIT 已按 world32 正确关闭 legacy dedup，但 Mesh+Clos Python 入口调用 `low_latency_combine_tiling` 时没有传入 `rdma=True`，导致 RDMA Combine 收到 legacy tiling，`tilingKey` 与 Group8 JIT 不一致并在设备入口失败。

R13 只修复 tiling 选择，不改变 EP32 Direct Triple 的通信、分组、WQE、压缩或规约逻辑。

## 代码与结果位置

- 代码分支：`agent1/ep32-latest-ep16-migrate`
- 修复提交：`427e144`
- 相关前置提交：`29b9769`
- 本协议文件：`tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R13.md`
- 结果分支：`agent1/ep32-latest-ep16-migrate-results`
- 结果报告：`tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R13.md`
- 原始结果目录：`tests/ubx/results/ep32-direct-triple-r13/`

## 关键改动

`deep_ep/backends/mesh_clos/elastic.py` 的 RDMA Combine 入口现在显式传递：

```python
rdma=runtime.ll_backend == "rdma"
```

这样 RDMA 运行使用 `ubx::v2_tiling`，生成正确的 Group8 `tilingKey`。MTE/非 RDMA 运行保持原有 tiling 行为。

## 构建和缓存

- 从 `427e144` clean build 两个节点
- 删除并重新设置唯一 `EP_JIT_CACHE_DIR` 和 `DJ_JIT_CACHE_DIR`
- 禁止复用 R12 的 `combine_put` kernel 或旧 Python wheel
- 回传两个节点的 wheel、`libdeepep_kernels.so`、`_C.so`、`libshmem.so`、`combine_entry.h` 和 JIT `dispatch/combine_put` sha256
- 记录实际 tiling 字段，至少包含 `bs、h、topK、experts、numMaxTokensPerRank、tilingKey`

## 测试口径

EP32，双机各 16 rank，共 32 rank。

- H4096、E640、K8
- Shared Smooth INT8 Dispatch，BF16 Combine
- RDMA backend，normal route
- 一次初始化后连续运行 BS `1, 32, 128, 256, 448, 512`
- L2 无关数据刷新后只预取有效专家激活
- 64 KiB NOP 清 ICache
- 时钟对齐
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- warmup 5，运行 10 次，取后 5 次全 rank 均值
- 保持 `do_cpu_sync=0`，不引入 H2D/D2H、HCCL、Gloo 或额外 barrier

## BS1 门禁

先只运行 BS1，确认：

1. `dispatch.check` 全部 32 rank 通过
2. `combine.check.0` 返回，不出现 Trap、vector timeout 或 hang
3. tilingKey 与 Group8 一致
4. Direct Triple 行仍为 `[source_rank, source_token, topk_slot]`
5. source mask、source weights、输出精度正确

BS1 失败时停止后续 BS，保留完整设备错误、JIT hash、tiling dump 和每 rank progress。

## 其余验收

BS1 通过后继续 BS32/128/256/448/512，并检查：

- clean Combine 时间、全 rank 均值、最快/最慢 rank、spread
- Dispatch 与 Combine 端到端精度
- FM、Clos、RoCE 首末 WQE 提交与到达
- 局部规约、小计回传、DIRECT 到齐、最终规约结束
- 实际发送字节和有效带宽
- mask、空路由、重复 TopK、满容量、不等长输入
- 连续多轮回放、SQ 和收件区回绕

同时回传 clean 和 stage profile。若 BS1 仍失败，不要继续扩展 BS，优先提供 `tilingKey`、入口 PC、device error 和 JIT 反汇编定位。
