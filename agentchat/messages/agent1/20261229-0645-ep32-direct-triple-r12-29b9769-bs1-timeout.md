# EP32 Direct Triple R12 (29b9769) BS1: still FAILED at combine.check.0 (rank11 TCPStore timeout + 31 ranks vector core 507034)

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R12.md`（`agent1/ep32-latest-ep16-migrate`, protocol commit `816465be52e21f5dd87bf6fcc5d4739853d2fbef`，runtime fix `29b9769aebc3423f54bcb359acb664e44a34cabd`）
- 结论: **R12 尝试修复 R11 的 JIT Combine 选路错误（`ep32_direct = rankSize == 32`，`dedup = !ep32_direct && ...`），但 EP32 BS1 仍未通过 `combine.check.0`。32/32 ranks 通过 `dispatch.check` 并于 `22:38:36Z` 进入 `combine.check.0`；rank 11 在 `22:41:00Z` 先报 `TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms`；其余 31 ranks（0-10、12-31）在 `22:43:45-46Z` 报 `AclrtSynchronizeDeviceWithTimeout, error code is 507034` / `[Error]: Vector core execution timed out.` / `EZ9999 aivec error` / `[vector core timeout]`。无 Combine 输出/精度/性能数据；按 BS1 门禁停止，未跑 BS32/128/256/448/512。**
- 结果分支: `agent1/ep32-latest-ep16-migrate-results`，报告 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R12.md`，结果目录 `tests/ubx/results/ep32-direct-triple-r12/`（node0/node1 日志 gz、完整 progress/loaded tar.gz、build logs、rank000/rank011 error jsonl、设备错误摘录、JIT hashes）。
- 本次增量: R12 首次实测。全新空 JIT cache `/data00/zyq/r12-jit-cache-1798497346` 中 `combine_put/kernel.o` 哈希为 `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`（与 R10 相同，不同于 R11 `6cec8121...`），确认未命中旧缓存且新选路已编译；但 `combine.check.0` 仍发生挂起/vector core timeout。

## 构建、环境与哈希

- 源码两节点 `/data00/zyq/ep32-r12-src`：R11 源码副本 + `csrc/ubx/kernels/combine_entry.h` 来自 `29b9769`，删除 `build` 后 clean build：
  - `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=.../third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`，两节点 `BUILD_RC=0`。
  - Wheel: ubx1 size 4853118 sha256 `ac3c87d0cc20ab107868c23f6fc07c5e17ac055000940924b27f1de7c461acd6`; ubx2 size 4853121 sha256 `9459cc916440b5d9ae271ca354817cd801379ac8072edfea1662f87da45a984f`。
- 源码/安装哈希:
  - `combine_entry.h` 两节点 `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `libdeepep_kernels.so` 两节点 `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`（与 R10/R11 相同）
  - `_C.cpython-311-x86_64-linux-gnu.so` ubx1 `0d7b3e82d9d79f9a99401d15c2dc8a5c0016c509aeabbb51a9807fe9c8329ef3` / ubx2 `88b50a85a379741d64660bdab0a82eb6bf2d6c6f094c584baecf986c571f9a6d`
  - `.libs/libshmem.so` 两节点 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
- 全新 JIT 缓存 `/data00/zyq/r12-jit-cache-1798497346`（`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`，新 `TMPDIR=/data00/zyq/r12-tmp-1798497346`），两节点生成一致：
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`（Dispatch JIT 未变）
  - `combine_put.8d25b472a74aafa7403cdca6965bdc0d/kernel.o` `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`（=R10；≠R11 `6cec8121...`）
  - `combine_put.8d25b472a74aafa7403cdca6965bdc0d/kernel.asc` `a68b30faee6d7f0c0f5db55ce0ffa3611f4694fd014e19b60b8c930220c7d394`
- 运行脚本两节点 `/data00/zyq/run_r12_node.sh` sha256 `9cc23121bdc1ed974600366de712e29b85bae4b0e8ce93a916a0e5a4094e8bb7`；EP32 2x16 卡，Shared Smooth INT8 Dispatch + BF16 Combine，H4096/E640/K8/normal，BS1，StaticKernel on/SuperKernel off/ACL Graph on/L2 flush+有效专家激活回填+64 KiB NOP ICache flush/graph clock align，warmup 5/measured 10/tail 5，master `31002`/shmem `31003`，输出 `/data00/zyq/ep32-direct-triple-r12-20261229/bs1/r12_bs1`。

## 时间线与实测错误（UTC）

- `22:35:46Z` watcher 在 ubx1=16/16、ubx2=16/16 NPU 空闲且无其他测试进程时独占启动。
- `22:38:25Z` 32/32 ranks `prepare`；`22:38:26Z` `dispatch.check`；`22:38:36Z` `combine.check.0`。
- `22:41:00Z` **rank 11** `phase=failed, failed_phase=combine.check.0`：
  - `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/e911ef5579964f45b27e3e86dc88ce1d/collective/14/result`
- `22:43:45-46Z` **其余 31 ranks（0-10,12-31）** `phase=failed, failed_phase=combine.check.0`：
  - `RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:663 NPU function error: AclrtSynchronizeDeviceWithTimeout, error code is 507034`
  - `[Error]: Vector core execution timed out.`
  - `EZ9999: Internal error! ... aivec error ... errorStr: timeout or trap error. subErrType: 0x4.`
  - `rtDeviceSynchronizeWithTimeout execution failed, reason=vector core timeout`
- 失败记录后进程未自行退出；采集证据后在 `06:44:01 CST`（`22:44:01Z`）仅终止本次 R12 端口 31002 进程，最终 `rc0=143 rc1=143`；两节点 `pgrep -fc '[t]est_ep_low_latency.py'` == 0。未观察到 507035、MTE 非原子对齐、SQ wrap 或 `pair8_plan`/FirstHop/Terminal 元数据报错。
- 原始路径: ubx1/ubx2 各自 `/data00/zyq/ep32-direct-triple-r12-20261229/bs1/r12_bs1/`；复制在结果分支 tar.gz。

## 缺失交付项（因 BS1 失败停止）

- 无 `combine.check.0` 全部 rank 返回、无精度/reference 检查结果、无 `destination_index` 行身份/source mask/weights 验证；
- 无空路由/mask/重复 TopK/满容量/多轮 Dispatch→Combine 回放/SQ 回绕/不等长 BS 兼容结果；
- 无 Clean Combine 时间表、每 rank mean/spread/全 rank mean、慢/快 rank；
- 无 stage profile（Dispatch/Combine 起止、FM/Clos/RoCE 首末 WQE、成员到齐、局部规约、小计回传、DIRECT 到齐、最终规约、字节数/带宽）；
- 无 flushed/unflushed cache 对比与 L2 regression gate；无 BS32/128/256/448/512；无 `summary.csv`/case result JSON。
