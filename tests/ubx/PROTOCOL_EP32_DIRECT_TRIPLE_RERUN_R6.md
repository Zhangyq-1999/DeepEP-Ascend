# EP32 Direct Triple R6 复测协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 固定代码提交 `debe145`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_RERUN_R6.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-rerun-r6/`

必须从 `debe145` 构建。不要复用 `0bd3837`、`86ca723` 或更早结果。此前结果中的 `token_type=0` 属于旧提交，不能作为当前代码结论。

构建前清理本机 JIT/kernel 缓存并使用本轮唯一缓存目录，禁止复用旧的 `libdeepep_kernels.so`。两台机器必须确认每张 NPU 只有本轮一个进程、每条 SHMEM session 只被本轮使用。回传 `dispatch.hpp`、设备 kernel/library 的 sha256，以及构建时间。若二进制哈希仍与 `86ca723` 相同，先停止测试并回传构建日志。

## 本轮变更

EP32 world32 继续使用 Direct Triple 元数据，不生成、不读取 `pair8_plan`，不进入旧 FirstHop/Terminal server-dedup 校验。有效行保持：

```text
destination_index[row] = [source_rank, source_token, topk_slot]
```

非 dedup 接收路径在完成 payload 和 destination_index 写入后，直接把 `token_type[row]` 写成 `Direct=1`。本轮不再从未对齐的 packet header 或 4B 行地址发起 MTE 小拷贝，避免 BS1 的设备非原子对齐异常。source_mask 仍由 Dispatch 从原始 TopK 路由生成，masked slot 不置位。Combine 保留原始 FP32 权重和三元组输入。

EP16 继续使用自己的 world16 kernel。EP32 不启用 EP16 机内 RDMA 分流，不增加 D2H、Host 动态选路、额外公开接口、全核 barrier 或重复拷贝。

## 环境与负载

一次初始化完成全部 BS，不能每个 BS 重新初始化通信资源。

- EP32，两机 32 rank，每机 16 rank
- Dispatch Shared Smooth INT8，Combine BF16
- H4096、E640、K8
- normal 均衡路由
- BS `1, 32, 128, 256, 448, 512`
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- 每轮先用无关数据冲刷 L2，再将本轮有效专家激活预取回 L2
- 64 KiB NOP 清 ICache
- 时钟同步拉齐 32 个 rank 后启动
- warmup 5 轮，正式 10 轮，取后 5 轮全 rank 均值
- 同时采集 clean 和 stage profile

## 必须先做的检查

1. `Dispatch check` 通过 source_mask、destination_index、send_counts、source_weights 和 Direct Triple 行语义检查。
2. `token_type[:rows]` 对所有有效行均为 `1`。
3. 不出现 `pair8_plan`、FirstHop、Terminal 或旧 Group4/FIRST_HOP 校验。
4. 设备日志无 MTE 非原子对齐错误、vector trap、timeout 或 SQ 回绕错误。

如果 BS1 的 Dispatch check 失败，先停止完整 sweep，只回传 admission、metadata check、kernel 名称、异常 core 和 PC。

## 性能与精度回传

每个 BS 回传 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢 rank 和 spread。stage profile 至少包含：

- FM、Clos、RoCE 首次和末次 WQE 提交
- 首个和最后一个成员到达
- 局部规约、小计回传、DIRECT 到齐和最终规约结束
- 三条链路实际字节数及有效带宽，区间从首个 WQE 提交到最后一次接收观测
- 发送、局部规约和最终规约核的空闲区间

验证单轮精度、连续 graph replay 精度、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕。若出现失败，优先回传失败 BS 的最小日志，不要继续占用整机跑剩余 sweep。
