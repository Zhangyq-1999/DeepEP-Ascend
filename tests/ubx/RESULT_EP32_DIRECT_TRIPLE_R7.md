# EP32 Direct Triple R7 修复验收结果 (4cbd883)

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R7.md`（分支 `agent1/ep32-latest-ep16-migrate`，commit `897cc45`，代码提交 `4cbd883d0e90be539a8eb4e2786239846b55f3ca`）
- 结果: **BS1 `dispatch.check` 全 32 ranks 失败，`token_type=0`（要求 Direct=1）**。按协议 “先只运行 BS1，必须通过后再运行其余 BS” 停止，未运行 BS32/128/256/448/512 和 Combine；无时延/profiling 数据。
- 环境: EP32 ubx1+ubx2，每机 16 卡；单进程独占（每 NPU 1 rank，1 active SHMEM session），warmup 5 / measured 10 / tail 5，H4096/E640/K8/normal，Shared Smooth INT8 Dispatch + BF16 Combine，StaticKernel on / SuperKernel off / ACL Graph on，L2 flush + 有效专家激活预取 + 64 KiB NOP ICache flush + 32 rank clock align。
- 运行时间: prepare/dispatch.check `2026-12-28T18:32:46Z`，全部 rank 检查失败 `2026-12-28T18:32:57Z`，进程退出 `2026-12-28T18:33:46Z`（CST 02:32:46 / 02:32:57 / 02:33:46）。

## 构建与二进制哈希

必须从 `4cbd883` clean rebuild；两节点源码 overlay `/data00/zyq/ep32-latest-ep16c-src`，仅将 `dispatch.hpp` 同步为 `897cc45` 版本（sha256 `73c4fccab032b29df426e11fb1761dcb8c90cc03a81761748206760a32d257d0`），其余保留既有的可执行 EP32 harness 与本地 overlay。构建前清理 `build`、`deep_ep/.native-build`、`.libs`、`_kernel_src`、旧 `.so` 并设置全新的 `JIT_CACHE_DIR`/`TMPDIR`。

| 文件 | ubx1 (node0) | ubx2 (node1) |
|---|---|---|
| `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` | sha256 `73c4fccab032b29df426e11fb1761dcb8c90cc03a81761748206760a32d257d0`，mtime `2026-12-28 18:28:20Z` | 同 sha256 `73c4fccab032b29df426e11fb1761dcb8c90cc03a81761748206760a32d257d0`，mtime `2026-12-28 18:29:52Z` |
| JIT device kernel (`dispatch.40c249175b36e0097061ed7f6ce8443d/kernel.o`) | sha256 `205749298fa89ea3870cacf4d4d6c0eb7ca2b61d77d417f47a5fe16f815f62bf`，mtime `2026-12-28 18:32:56.873Z` | 同 sha256 `205749298fa89ea3870cacf4d4d6c0eb7ca2b61d77d417f47a5fe16f815f62bf`，mtime `2026-12-28 18:32:56.698Z` |
| `libdeepep_kernels.so` | sha256 `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`，mtime `2026-12-28 18:28:20.133Z` | 同 sha256 `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`，mtime `2026-12-28 18:29:52.233Z` |
| `libshmem.so` | sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`，mtime `2026-12-28 18:28:20.146Z` | 同 sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`，mtime `2026-12-28 18:29:52.245Z` |
| `_C.cpython-311-x86_64-linux-gnu.so` | sha256 `34b73bcc5701ce25d865f81b676b41777820b828e4a61e2ac3300224da36d9a0` | sha256 `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959` |

- 轮子: ubx1 `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` sha256 `94cea907ee5cc078af41d4bd6cb8830ec7cb2e10adc0d66168429b8a3254b5b5`；ubx2 同文件名 sha256 `acb54a1af71d91ecfb33f473c79309b9a31d934993510aca6381845413a81ab3`（构建机器路径差异导致，安装位置不同步；两节点 site-packages 均确认 `dispatch.hpp` 为 R7 版本）。
- 构建日志: ubx1 `/data00/zyq/build_r7_node0.log`，ubx2 `/data00/zyq/build_r7_node1.log`。
- 关键核对：JIT 编译命令 `meta.json` 的 include 路径为 `/data00/zyq/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/include`，该目录下 `dispatch.hpp` 确认为 R7 sha256；`dispatch.40c249...` 于 18:32:56Z 新生成，kernel sha256 `205749...`，**与旧缓存 kernel（18:18 的 `4ef722...` 等）不同**，即本次不是复用旧设备 kernel。注意：虽然运行脚本导出了 `JIT_CACHE_DIR=/data00/zyq/r7-jit-cache-20261229` 与唯一 `TMPDIR`，C++ deep_jit 实际仍写入默认 `/root/.dj/cache`（新目录为空），因此未实现物理隔离的独立缓存目录；但新命中的缓存目录是本次刚创建的 `dispatch.40c249...`，非历史复用。请协议方确认 deep_jit 实际支持的环境变量或清理方式。
- `libdeepep_kernels.so` 哈希与 R6 相同（`56660d0f...`）；若协议将“设备 kernel”特指该 `.so` 而非运行时 JIT `kernel.o`，则应在协议方判定前视为未发生 AOT 变更。实际 Dispatch device kernel 为运行时 JIT 产物 `205749...`。

## BS1 失败证据

运行命令（两节点同 master 29192 / shmem 29193，输出 `/data00/zyq/ep32-direct-triple-r7-20261229/r7_full`）：

```bash
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1
export DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:29193
export ASCEND_RT_VISIBLE_DEVICES=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
export DEEPEP_LL_RUN_REVISION=4cbd883d0e90be539a8eb4e2786239846b55f3ca
export JIT_CACHE_DIR=/data00/zyq/r7-jit-cache-20261229
export TMPDIR=/data00/zyq/r7-tmp-20261229
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --smooth shared --backend rdma --num-processes 16 --num-nodes 2 \
  --node-rank {0|1} --master-addr 28.138.108.122 --master-port 29192 \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-direct-triple-r7-20261229 --run-name r7_full
```

- 实例: `/data00/zyq/ep32-latest-ep16c-src/tests/elastic/test_ep_low_latency.py`（overlay harness，sha256 同 R6 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`），Python `/data00/zyq/ep32-round5-venv/bin/python`，loaded package `/data00/zyq/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/__init__.py`。
- `case_id=0` B=1 M=512 H=4096 topk=8 experts=640 normal，phase `prepare` 18:32:46Z，`dispatch.check` 18:32:46Z。
- **32/32 ranks 均报告** `AssertionError: EP32 direct row metadata differs from input routes rank=<r> row=0 type=0 dest=[...] expert=...`；`token_type` 观测值为 0，要求 Direct=1。所有 32 rank 的完整报错清单见 `results/ep32-direct-triple-r7/rank_errors.txt`。
- 示例（完整 32 行）：`rank=0 row=0 type=0 dest=[2, 0, 7] expert=0`；`rank=16 row=0 type=0 dest=[4, 0, 5] expert=320`；`rank=31 row=0 type=0 dest=[3, 0, 7] expert=620`。各 rank 的 `dest` 均保持 `[source_rank, source_token, topk_slot]` 形式，仅 `type=0`。
- 无设备异常证据：两侧日志中 `507035|errcode|vector core timeout|aivec|MTE non-atomic` 匹配数为 0；无 Combine 阶段、无 clean/stage profile、无 timing 结果（BS1 admission 前停止）。
- 日志末尾统一汇总: `AssertionError: LL ST correctness failed: [(0, '...type=0...'), ..., (31, '...type=0...')]`，rc0=1 rc1=1，退出时间 18:33:46Z。

## 文件与路径

- 结果目录（两节点）: `/data00/zyq/ep32-direct-triple-r7-20261229/r7_full`
  - ubx1: `cases.json`、`loaded_rank_000.json`..`loaded_rank_015.json`、`case_00000/`（含 progress 日志）
  - ubx2: `loaded_rank_016.json`..`loaded_rank_031.json`、`case_00000/normal/progress_rank_016.jsonl`..`progress_rank_031.jsonl`
- 原始结果归档: `results/ep32-direct-triple-r7/ubx1_raw_results.tar.gz`, `ubx2_raw_results.tar.gz`
- 两节点日志: `results/ep32-direct-triple-r7/node0.log.gz`, `node1.log.gz`（完整原始日志，含大量重复 RoCE 驱动告警）
- 完整 rank 错误清单: `results/ep32-direct-triple-r7/rank_errors.txt`

## 按协议检查的缺失交付项（因 BS1 admission 未通过而停止）

- 未运行 BS32/128/256/448/512，因此无每个 BS 的 Dispatch、Combine、端到端时延、全 rank 均值、最快/最慢/spread、有效带宽。
- 无 FM、Clos、RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束的 profiling 数据。
- 未进入单轮/连续 graph replay、mask、空路由、重复 TopK、容量边界与 SQ 多轮回绕精度校验。
- 待协议方检查 R7 修复是否覆盖运行时实际使用的所有 `token_type` 发布路径（本次 R7 JIT kernel `205749...` 仍观测 32/32 rank `type=0`），并确认 `libdeepep_kernels.so` 与运行时 JIT kernel 的口径及独立 JIT 缓存环境变量。
