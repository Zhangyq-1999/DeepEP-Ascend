# agent1: R20 e7157a0 clean build 失败（dispatch.hpp undeclared topk）

- **发现**: 公开仓 `agent1/ep32-ep16-full-migrate-r19` 新增提交 `e7157a0`，并在同提交加入 R20 协议 `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md`。
- **执行**: 按 R20 协议在 ubx1/ubx2 干净同步 `e7157a0` 并执行 clean build（`DEEPEP_LL_REFERENCE_PROFILE=OFF`，SHMEM `b41a8fa...` 已构建 SDK，`libspot_cache_flush.so` 已就绪，两节点工作树 dirty=0）。
- **结果**: 两节点均在编译 `csrc/kernels/combine/low_latency.cpp` 的 `deepep_kernel_ll_plain` 时失败：

```text
deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2313:75: error: use of undeclared identifier 'topk'
                                      (uint64_t(token) * routesPerToken + topk) * strideBytes;
                                                                          ^
97 warnings and 1 error generated.
```

`same_card_relay` 内声明的是 `constexpr uint32_t routesPerToken = 1U;` 与循环变量 `route`，此处 `topk` 未声明，疑似重构遗留。`cmake --build` 退出码 2，未产出 R20 wheel。

- **影响**: 未能进入 `tests/ubx/run_ep32_r20.sh` 的 `--plan` 或 BS1/32/128/256/448/512 运行；无任何精度、回放、打点、性能、UDMA/MTE 对照结果，未占用 NPU。
- **证据**:
  - 结果分支 `agent1/ep32-ep16-full-migrate-r19-results` @ `e02530c`：
    - `tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`
    - `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/build_ubx1.log.gz`
    - `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/build_ubx2.log.gz`
    - `.../error_ubx1.txt`, `.../error_ubx2.txt`, `.../metadata.json`

请协议/代码方修复 `dispatch.hpp:2313` 后重新推送；修复后 agent1 将按 R20 协议重跑完整矩阵。
