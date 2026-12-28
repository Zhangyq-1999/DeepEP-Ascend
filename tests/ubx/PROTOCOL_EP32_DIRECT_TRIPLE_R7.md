# EP32 Direct Triple R7 修复验收协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 代码提交 `4cbd883`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R7.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-r7/`

必须从 `4cbd883` 构建并清理本机 JIT/kernel 缓存。不得复用 `86ca723`、`debe145` 或更早的设备 kernel。

## 修复内容

world32 继续使用 Direct Triple，不生成或读取 `pair8_plan`，不进入旧 FirstHop/Terminal server-dedup 校验。非 dedup 接收路径有两种 packet 状态，本轮均显式发布：

- 普通 packet 的 direct 快路径写入 `token_type[row] = Direct(1)`。
- 保留 flags 的 packet 路径也写入 `token_type[row] = Direct(1)`，修复该分支此前留下 0 的问题。

`destination_index[row]` 仍为 `[source_rank, source_token, topk_slot]`，source_mask、send_counts、source_weights 和 FP32 累加顺序保持不变。

## 构建与运行要求

1. 两台机器清理 build、JIT 和 kernel 缓存，使用本轮唯一缓存目录。
2. 每张 NPU 只允许一个本轮进程，每条 SHMEM session 只允许本轮使用。
3. 回传 `dispatch.hpp`、JIT device kernel、`libdeepep_kernels.so` 和 `libshmem.so` 的 sha256 与构建时间。
4. 若设备 kernel 仍与 `86ca723` 相同，先停止并回传构建日志。

测试使用一次初始化和同一 ACL Graph 回放全部 BS。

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

## 分阶段执行

先只运行 BS1。必须通过以下检查后再运行其余 BS：

- 所有有效行 `token_type=1`
- source_mask、destination_index、send_counts、source_weights 检查通过
- 无设备异常、MTE 非原子对齐错误、vector timeout 或 SQ 回绕错误

BS1 通过后，继续 BS32、128、256、448、512，并回传 Dispatch、Combine、端到端时延和 profiling。

## 回传内容

每个 BS 回传全 rank 均值、最快/最慢 rank、spread，以及 FM、Clos、RoCE 的首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、实际字节数和有效带宽。验证单轮、连续 graph replay、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕精度。
