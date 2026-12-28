# EP32 Direct Triple R10 (90c1896) BS1: Dispatch check passed all 32 ranks (token_type=1), Combine check.0 hang persists; rank11 TCPStore timeout

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R10.md`（`agent1/ep32-latest-ep16-migrate`, commit `305ed09`，code `90c1896`）
- 结论: **BS1 `dispatch.check` 全 32 ranks 通过（Direct metadata + 恢复的 `token_type==1` 校验通过）；`combine.check.0` 在 32/32 ranks 开始后仍挂起。144s 时 rank 11 在 `agree_check` 等 `collective/14/check.status` 120s 超时，报 `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms`，其余 31 ranks 停在 `combine.check.0` 无返回。无 `507035`/vector timeout/MTE 对齐错误。已停止本轮，未跑 BS32/128/256/448/512，无时延/profiling 数据。**
- 结果分支: `agent1/ep32-latest-ep16-migrate-results` commit `a8b55be816057575025ef7e531ccb6b689fc2bc9`，报告 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R10.md`，结果目录 `tests/ubx/results/ep32-direct-triple-r10/`（node0/node1 日志 gz、原始 progress/loaded tar.gz、build logs）。
- 本次增量: R10 首次实测；token_type 初始化修复已被验证（`dispatch.check` 含 type==1 全部通过），但 Combine check.0 挂起未消失，并新出现 rank11 `check.status` TCPStore 120s 超时。

## 构建、环境与哈希

- 新独立源码目录 `/data00/zyq/ep32-r10-src` 由 `git archive 90c1896` 导出，两节点 clean build（`pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`）rc=0。
- Wheel: ubx1 size 4853017 sha256 `b3d641294b0b811da4136d1f23dcd6fd2a2df9fad967b31d4affd31e676117b4`; ubx2 size 4853014 sha256 `61cc5ce3f3047368a24990ef0326c78d337da3338f81fda7fe7b9c776041a4bb`。
- 源码/安装文件（两节点一致）:
  - `csrc/kernels/combine/low_latency.cpp` `174c2ce4400311a1c4338714ccb4ce17436c4456299ddff602eb850b992fe2e7`
  - `deep_ep/backends/mesh_clos/elastic.py` `ee0826da6e2fb5033df6963b35308ada765347861a40f68a89c4d99b1dcea66a`（site-packages 已确认同哈希并包含 `torch.ones((c,), dtype=torch.int32, ...)` world32 rdma token_type 初始化）
  - `dispatch.hpp` `3cdaa248fcfc3ea87d00cf02d908e599f1c01f242bbb5c52613b07becf1a43f3`
  - harness `tests/elastic/test_ep_low_latency.py` `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`（既有 stage-profile/cache overlay；按 R10 放行条件恢复 `if types[i] != 1 or not valid:`）
- 唯一缓存目录 `/data00/zyq/r10-jit-cache-1798490022`（`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR` 生效，新 `TMPDIR`）：
  - `dispatch.e5f6d2b7.../kernel.o` `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`
  - `combine_put.10d17e28.../kernel.o` `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
  - **协议注意项**: 这两个 JIT 源文件相对 R9 未变，因此 sha256 与 R9 相同（新目录重新生成，非缓存复用）。R10 Combine `low_latency.cpp` 编入预构建库：`libdeepep_kernels.so` 两节点由 R9 `59b17753...` 变为 **`94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`**；`_C` 变为 ubx1 `90ef0972...` / ubx2 `918bd848...`；`libshmem.so` 仍 `d1e9797d...`。已实际加载 90c1896 产物。若协议把“JIT 哈希变化”作为硬 gate，请确认该 gate 是否应改比对 `libdeepep_kernels.so`/`_C`。
- 命令: 两节点 `/data00/zyq/run_r10_node.sh` sha256 `7c0d3d57c616e1ec2db1ef26e72c2d219b02f5448916704c20e6ce8917e3995e`；EP32 2x16 卡，Shared Smooth INT8 Dispatch + BF16 Combine，H4096/E640/K8/normal，BS1，StaticKernel on/SuperKernel off/ACL Graph on，L2 flush + 有效专家激活回填 + 64 KiB NOP ICache flush + clock align，warmup 5/measured 10/tail 5，master `30892`/shmem `30893`，每 NPU 单进程，输出 `/data00/zyq/ep32-direct-triple-r10-20261229/bs1`。

## 时间线与证据

- 等待 ubx1 空闲约 20min（04:14 起 ubx1 被其他任务占用 `npu-smi 0/16`，watcher 持续轮询；04:33:42 CST 两节点 16/16 空闲后独占启动；运行期无冲突）。
- `prepare` `20:36:05Z`；`dispatch.check` `20:36:05Z`；`combine.check.0` `20:36:15Z`（32/32 ranks 记录）。
- 32/32 ranks 通过 `dispatch.check` 并进入 `combine.check.0`。
- `20:38:39Z` rank11 `phase=failed, failed_phase=combine.check.0, error=RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/64234cd58f1f4940a3eed1f0325c1738/collective/14/result`；traceback `test_ep_low_latency.py:2729 agree_check(check_combine,...)` -> `host_gather`。
- combine.check.0 开始后 144s 时，除 rank11 报 timeout 外，其余 31 ranks（含 ubx2 rank16-31 全部、ubx1 其余15个）仍最后状态为 `combine.check.0`，无返回。
- `20:39:20Z`（CST 04:39:20）停止本轮自进程，`rc0=143 rc1=143`；两节点无 `test_ep_low_latency.py.*30892` 残留；stdout 无 device/vector timeout/MTE/SQ 异常，无异常 core/PC。
- 原始结果路径: ubx1 `/data00/zyq/ep32-direct-triple-r10-20261229/bs1/r10_bs1/`（rank0-15），ubx2 同路径（rank16-31）；完整复制在结果分支 tar.gz。

## 缺失交付项（因 BS1 Combine hang 停止）

- 无 Combine check 结果/精度结论、无时延；
- 无 Dispatch/Combine/端到端全 rank 均值、最快/最慢 rank、spread、字节数/带宽；
- 无 BS32/128/256/448/512；
- 无 FM/Clos/RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束 stage profile；
- 未做 graph replay/mask/空路由/重复 TopK/容量边界/SQ 回绕精度校验；
- 无 `summary.csv`/case 结果 JSON。
