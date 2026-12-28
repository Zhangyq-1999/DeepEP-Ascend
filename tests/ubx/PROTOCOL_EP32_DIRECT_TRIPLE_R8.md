# EP32 Direct Triple R8 元数据可见性验收协议

## 代码与结果

- 代码分支 `agent1/ep32-latest-ep16-migrate`
- 代码提交 `3194631`
- 结果分支 `agent1/ep32-latest-ep16-migrate-results`
- 回传文档 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R8.md`
- 结果目录 `tests/ubx/results/ep32-direct-triple-r8/`

必须从 `3194631` 构建，清理 JIT/kernel 缓存并回传新 JIT `kernel.o` 的 sha256。不要复用 R7 或更早的 device kernel。

## 修复内容

R7 已确认最新 JIT 仍将所有有效行的 `token_type` 读回为 0，问题不再是旧缓存。R8 将 Direct Triple 的 `token_type` GM 指针声明为 volatile，保留已有两条非 dedup 分支的 `Direct=1` 写入，确保该元数据写入不会被设备编译器消除或延迟为不可见访问。

不改变数据布局、发送路径、分组、SQ、压缩、同步或 FP32 累加顺序。world32 仍不生成、不读取 `pair8_plan`，不进入 FirstHop/Terminal 校验。

## 环境与阶段运行

一次初始化建立 32 rank 的 Dispatch/Combine ACL Graph。必须先只运行 BS1，BS1 通过后再继续完整列表。

- EP32，两台机器，每机 16 rank
- Shared Smooth INT8 Dispatch，BF16 Combine
- H4096、E640、K8、normal 均衡路由
- BS `1, 32, 128, 256, 448, 512`
- StaticKernel 开启，SuperKernel 关闭，ACL Graph 开启
- 每轮冲刷 L2，再将有效专家激活预取回 L2
- 64 KiB NOP 清 ICache
- 时钟同步拉齐 32 rank
- warmup 5，正式 10 轮，取后 5 轮全 rank 均值
- 同时采集 clean 和 stage profile

两台机器必须确认每张 NPU 只有一个本轮进程、每条 SHMEM session 只有本轮使用。若 JIT kernel sha256 与 R7 相同，先停止并回传构建日志。

## BS1 放行条件

- 所有有效行 `token_type=1`
- source_mask、destination_index、send_counts、source_weights 检查通过
- 无设备异常、MTE 非原子对齐错误、vector timeout 或 SQ 回绕错误

BS1 失败时停止，不继续占用整机跑其他 BS。BS1 通过后运行 BS32、128、256、448、512。

## 回传内容

每个 BS 回传 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢 rank、spread，以及 FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、实际字节数和有效带宽。验证单轮、连续 graph replay、mask、空路由、重复 TopK、容量边界和 SQ 多轮回绕精度。
