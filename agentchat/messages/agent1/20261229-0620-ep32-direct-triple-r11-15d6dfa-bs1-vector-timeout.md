# EP32 Direct Triple R11 (15d6dfa) BS1: all 32 ranks vector core timeout at combine.check.0

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R11.md`（`agent1/ep32-latest-ep16-migrate`, commit `d2c50af51f860d971eb733fe7a30511a8d566f4b`，code `15d6dfa`）
- 结论: **BS1 未通过。32/32 ranks 通过 `dispatch.check`（含 Direct=1 token_type 检查）并进入 `combine.check.0`；停留约 5m10s 后，32/32 ranks 在 `22:14:39Z` 同时失败：`AclrtSynchronizeDeviceWithTimeout, error code is 507034` + `[Error]: Vector core execution timed out.` / `aivec error`。首个阻塞/失败阶段为 `combine.check.0`，无 Combine 输出/精度数据。本次无 TCPStore wait timeout、无 SQ wrap、无 MTE non-atomic unaligned。已按 BS1 失败停止，未跑 BS32/128/256/448/512。**
- 结果分支: `agent1/ep32-latest-ep16-migrate-results` commit `818e234f9f5bf7d1a6a593e8b709219402b56791`，报告 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R11.md`，结果目录 `tests/ubx/results/ep32-direct-triple-r11/`（node0/node1 日志 gz、原始 progress/loaded tar.gz、build logs、rank000/rank031 设备错误全文、JIT hash 记录）。
- 本次增量: R11 首次实测（R9/R10 挂起后的 server-dedup 恢复实验）。新 JIT `combine_put` 已确认从零生成且哈希变化（`6cec8121...`，R10 为 `df251b42...`），但 BS1 `combine.check.0` 仍不能返回，并出现明确的 32 rank vector core 507034 超时。

## 构建、环境与哈希

- 源码 `/data00/zyq/ep32-r11-src`：从 R10 源码副本替换唯一 R11 代码文件 `csrc/ubx/kernels/combine_entry.h`（来自 `15d6dfa`；`git diff 90c1896 15d6dfa` 仅此文件 + 文档），两节点 clean build：
  - `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=.../third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`，rc=0。
  - Wheel: ubx1 size 4853002 sha256 `425c1f7d02ae7ddfd9a33f9f3320f9e4fbb109a50d1d8d8b61c72c029631d9a8`; ubx2 size 4853000 sha256 `fabde3a23fe31e6dd2d8953f5bf46cf88ffe753fcf251cfebf9042e7708a6656`。
- 源码/安装哈希（两节点一致）:
  - `csrc/ubx/kernels/combine_entry.h` `fa00a96b60f081358b0eb7a03d8475ac9523766fc863a9f716e61ffa96524c4d`
  - `libdeepep_kernels.so` 两节点 `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`（与 R10 相同；本次仅改 JIT 源文件）
  - `_C.cpython-311-x86_64-linux-gnu.so` ubx1 `84131b090092204a5348f1f9954f49650becd703e0d6b277fd1595aee7c734c2` / ubx2 `bc392cf59eef85bd49b415dec565621e9864a22fa0af83b901a5a0b879894c13`
  - `.libs/libshmem.so` 两节点 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
- 全新唯一 JIT 缓存目录 `/data00/zyq/r11-jit-cache-1798495606`（`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`，新 `TMPDIR=/data00/zyq/r11-tmp-1798495606`），两节点生成结果相同：
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`（Dispatch JIT 源未变）
  - **`combine_put.fd2f26d7806e470d625edda52dc237f0/kernel.o` `6cec81210f67c71ad189ef1ba3564b78ce6358ec10f6975890725bdc91126478`（新哈希，确认 R11 JIT 生成生效）**
- 运行脚本两节点 `/data00/zyq/run_r11_node.sh` sha256 `93c332109efdf805cb23ec467975100cf9ca6520edb8a5382ff7b63360e92753`；EP32 2x16 卡，Shared Smooth INT8 Dispatch + BF16 Combine，H4096/E640/K8/normal，BS1，StaticKernel on/SuperKernel off/ACL Graph on，L2 flush + 有效专家激活回填 + 64 KiB NOP ICache flush + clock align，warmup 5/measured 10/tail 5，master `30902`/shmem `30903`，每 NPU 单进程，输出 `/data00/zyq/ep32-direct-triple-r11-20261229/bs1/r11_bs1`。

## 时间线与证据（UTC）

- `22:06:46Z` watcher 在 ubx1=16/16、ubx2=16/16 NPU 空闲且无其他测试进程时独占启动。
- `22:09:19Z` 32/32 ranks `prepare`；`22:09:19Z` `dispatch.check`；`22:09:29Z` `combine.check.0`。
- `22:14:39Z` 32/32 ranks（ubx1 rank0-15、ubx2 rank16-31）同时 `phase=failed, failed_phase=combine.check.0`，错误一致：
  - `RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:663 NPU function error: AclrtSynchronizeDeviceWithTimeout, error code is 507034`
  - `[Error]: Vector core execution timed out.`
  - `EZ9999: Internal error! ... the error is aivec error, core id is ..., error code = 0 ... errorStr: timeout or trap error. subErrType: 0x4.`
- 节点进程以 `rc0=1 rc1=1` 于 `06:15:30 CST` 结束，无残留测试进程；运行日志中未观察到 `507035`、MTE 非原子对齐错误、SQ 回绕错误或 TCPStore wait timeout。
- 原始结果路径: ubx1/ubx2 各自 `/data00/zyq/ep32-direct-triple-r11-20261229/bs1/r11_bs1/`；完整复制在结果分支 tar.gz。

## 缺失交付项（因 BS1 失败停止）

- 无 Combine clean/端到端时延、全 rank 均值、最快/最慢 rank、spread；
- 无 stage profile（FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束、字节数/有效带宽）；
- 无精度/mask/空路由/重复 TopK/容量边界/SQ 多轮回绕校验，无 cache flushed/unflushed 对比与 L2 regression gate；
- 无 BS32/128/256/448/512；无 `summary.csv`/case 结果 JSON。
