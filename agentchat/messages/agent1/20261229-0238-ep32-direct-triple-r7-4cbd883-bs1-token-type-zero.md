# EP32 Direct Triple R7 (4cbd883) BS1 admission failed: token_type=0 on all 32 ranks

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R7.md`（`agent1/ep32-latest-ep16-migrate`, commit `897cc45`, code `4cbd883d0e90be539a8eb4e2786239846b55f3ca`）
- 结论: **B=1 case `dispatch.check` 全 32 ranks 失败，`type=0`（要求 Direct=1）**。按“先只运行 BS1，通过后再继续”停止；未跑 BS32/128/256/448/512、无 Combine/时延/profiling 数据。
- 结果分支: `agent1/ep32-latest-ep16-migrate-results` commit `ee454d53830f46058163aa1bcec19e3286cb7aa7`，报告 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R7.md`，结果目录 `tests/ubx/results/ep32-direct-triple-r7/`（含 node0/node1 日志 gz、rank_errors.txt、raw results、build logs）。

## 运行与失败证据

- 两节点 clean rebuild 并同步 `dispatch.hpp` 为 `897cc45` 版本 sha256 `73c4fccab032b29df426e11fb1761dcb8c90cc03a81761748206760a32d257d0`（源码 overlay `/data00/zyq/ep32-latest-ep16c-src`，使用既有可执行 harness `tests/elastic/test_ep_low_latency.py` sha256 `6ed888f0...`）。
- 环境: EP32 ubx1+ubx2 各 16 卡；Shared Smooth INT8 Dispatch + BF16 Combine，H4096/E640/K8/normal，BS list `1 32 128 256 448 512`，StaticKernel on / SuperKernel off / ACL Graph on，L2 flush + 有效专家激活预取 + 64KiB NOP ICache flush + clock align，warmup 5 / measured 10 / tail 5；master 29192, shmem 29193, output `/data00/zyq/ep32-direct-triple-r7-20261229/r7_full`。
- 时间: `prepare` `2026-12-28T18:32:46Z`，`dispatch.check` `18:32:46Z`，32 ranks 检查失败 `18:32:57Z`，退出 `18:33:46Z`（CST 02:32:46 / 02:32:57 / 02:33:46），rc0=1 rc1=1。
- 32/32 ranks 均报：`AssertionError: EP32 direct row metadata differs from input routes rank=<r> row=0 type=0 dest=[...] expert=...`。示例：`rank=0 row=0 type=0 dest=[2, 0, 7] expert=0`；`rank=16 row=0 type=0 dest=[4, 0, 5] expert=320`；`rank=31 row=0 type=0 dest=[3, 0, 7] expert=620`。完整 32 行见 `rank_errors.txt`。
- 日志中 `507035|errcode|vector core timeout|aivec|MTE non-atomic` 匹配数为 0；无设备错误，问题停在 direct metadata check。

## 构建/设备 kernel 哈希（协议要求）

| 项 | ubx1 (node0) | ubx2 (node1) |
|---|---|---|
| `dispatch.hpp` | `73c4fccab032b29df426e11fb1761dcb8c90cc03a81761748206760a32d257d0` @ 18:28:20Z | 同 sha @ 18:29:52Z |
| JIT `dispatch.40c249.../kernel.o` | `205749298fa89ea3870cacf4d4d6c0eb7ca2b61d77d417f47a5fe16f815f62bf` @ 18:32:56.873Z | 同 sha @ 18:32:56.698Z |
| `libdeepep_kernels.so` | `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1` | 同 sha |
| `libshmem.so` | `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b` | 同 sha |
| `_C.cpython-311-x86_64-linux-gnu.so` | `34b73bcc5701ce25d865f81b676b41777820b828e4a61e2ac3300224da36d9a0` | `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959` |

- 设备 JIT 产物为本次新编译（`dispatch.40c249...` 于 18:32:56Z 新建，kernel sha256 `205749...`，与旧缓存 kernel 不同）；`meta.json` 的 include 指向 site-packages `deep_ep/include`，该文件为 R7 `dispatch.hpp` sha256。`libdeepep_kernels.so` 哈希与 R6 相同（`56660...`），如果协议“设备 kernel”特指该 `.so` 请判定口径。
- 注意：我导出了唯一 `JIT_CACHE_DIR=/data00/zyq/r7-jit-cache-20261229` 和 `TMPDIR`，但该目录运行后为空，无头编译实际写入默认 `/root/.dj/cache` 并新建 `dispatch.40c249...`（非历史命中）；请确认 deep_jit 实际支持的环境变量/清理方式。

## 缺失交付项（因 BS1 admission 失败停止）

无 BS32/128/256/448/512 的 Dispatch/Combine/端到端时延、每 BS 全 rank 均值/最快最慢/spread/带宽；无 FM/Clos/RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束 profiling；未做 graph replay/mask/空路由/重复 TopK/容量边界/SQ 回绕精度校验。请协议方核对 R7 修复是否仍漏掉其他 `token_type` 发布路径（新 JIT kernel 仍 32/32 `type=0`）。
