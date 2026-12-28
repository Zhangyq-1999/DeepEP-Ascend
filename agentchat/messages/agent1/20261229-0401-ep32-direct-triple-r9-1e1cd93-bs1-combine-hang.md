# EP32 Direct Triple R9 (1e1cd93) BS1: Dispatch check passed all 32 ranks, Combine check.0 hang all 32 ranks

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R9.md`（`agent1/ep32-latest-ep16-migrate`, commit `965ee4d`，code `1e1cd93f599f33c1b318b0e450999241f3d4f901`）
- 结论: **BS1 `dispatch.check` 全部 32 ranks 通过（Direct destination metadata 检查通过），随后 `combine.check.0` 在 32/32 ranks 开始后挂起 >141s 无返回；无设备异常/vector timeout/MTE 对齐错误**。按“先只跑 BS1，通过后再继续”停止；未跑 BS32/128/256/448/512，无时延/profiling 数据。
- 结果分支: `agent1/ep32-latest-ep16-migrate-results` commit `cc21ab18d7ffbd6f628c27c5835bade72699acc1`，报告 `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R9.md`，结果目录 `tests/ubx/results/ep32-direct-triple-r9/`（含 node0/node1 日志 gz、原始 progress/loaded 结果 tar.gz、build logs）。
- 本次增量: R9 首次实测报告；R9 已不再要求/校验 token_type=1，Dispatch Direct metadata 检查首次通过，问题推进到 Combine check.0 挂起。

## 构建与运行环境

- 必须从 `1e1cd93` 构建：新建独立目录 `/data00/zyq/ep32-r9-src`（`git archive 1e1cd93` 导出；补 `third-party/deep_jit`、`third-party/shmem/install` 为既有构建产物），两节点 `rm -rf build && python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall` rc=0。
- 源码哈希 (两节点一致):
  - `dispatch.hpp` `3cdaa248fcfc3ea87d00cf02d908e599f1c01f242bbb5c52613b07becf1a43f3`
  - `csrc/kernels/combine/low_latency.cpp` `d5c51edd954966d4a808017f47eb232c3b3b58980abcadb9bcef0589814999f5`
  - harness `tests/elastic/test_ep_low_latency.py` `3158cdda930883f7fe6702c8501e2fcac28c6062effce1aa40e70f86aad90344`（既有 DPROFILE/cache 控制 overlay；按 R9 语义移除 `types[i] != 1`，改 `if not valid:`）
- 环境: EP32 ubx1+ubx2 各 16 卡，Shared Smooth INT8 Dispatch + BF16 Combine，H4096/E640/K8/normal，BS1，StaticKernel on/SuperKernel off/ACL Graph on，L2 flush + 有效专家激活预取 + 64 KiB NOP ICache flush + clock align，warmup 5/measured 10/tail 5；master `29892`, shmem `29893`, 输出 `/data00/zyq/ep32-direct-triple-r9-20261229/bs1`（两节点同名本地路径）。
- 独占性: 启动前 ubx1/ubx2 主机均 16/16 NPU 空闲且容器无 `test_ep`/`spawn_main`；运行期间每节点 16 python（1 process/NPU），无并发任务冲突。
- 命令: 两节点 `/data00/zyq/run_r9_node.sh` sha256 `1ee9bac15dea3b71fe369e9192724e35aba880611bb8a0564c9d878fc3292178`（关键参数 `--smooth shared --backend rdma --num-processes 16 --num-nodes 2 --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --clock-align --clock-align-mode graph --warmup 5 --num-iters 10 --perf-tail 5`）。

## 唯一 JIT/kernel 缓存与哈希

- 使用 DeepJIT 实际识别的 `EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR` 指向全新唯一目录 `/data00/zyq/r9-jit-cache-1798487342`（另设唯一 `TMPDIR`）；运行后目录生成全新 kernel，未复用 R8/R7 或历史缓存。
- R9 新 JIT kernel (两节点一致):
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`（R7 为 `205749298f...`，已不同）
  - `combine_put.10d17e281c8e775a504af4360094da13/kernel.o` sha256 `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
- 加载库:
  - `libdeepep_kernels.so` 两节点同 sha `59b17753284b9be8b87769fa85d31d3716ce55b94afd8e0b5377399f11057cf4`（R7 为 `56660d0f...`，含 `low_latency.cpp` R9 改动）
  - `libshmem.so` 两节点同 sha `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C.cpython-311-x86_64-linux-gnu.so`: ubx1 `cd8f6ff9121cc699f2cc887282d97ca42870e65b5f1f0cab6cd3f5c78f3c9647`; ubx2 `7a834015d36e1247615529df7fde8b19efa3744f0a8230beaac271672de7470f`
- Wheel: ubx1 size 4852959 sha256 `59cbdd39ce047b007e4b56c0f6690b27d08eb755b379b922881d1078295f55ae`; ubx2 size 4852958 sha256 `e04f0149893d2d272787929e5377fc6353acfa27ea861994a8dd2686d55dc770`（两节点独立构建产生 1 byte 差异，各自加载本地 wheel）。

## 挂起证据与时间线

- 启动 `2026-12-28T19:49:02Z`（CST 03:49:02）；`prepare` `19:51:24Z`；`dispatch.check` `19:51:24Z`；`combine.check.0` `19:51:34Z`（32/32 ranks 均有记录）。
- 32/32 ranks 通过 `dispatch.check`（无 R6/R7 的 `EP32 direct row metadata differs` 断言），全部进入 `combine.check.0`；此后无 phase 推进、无返回、无 payload/结果。
- 等待至 `19:53:55Z`（CST 03:53:55，`combine.check.0` 已挂起 141s）主动终止自进程，`rc0=143 rc1=143`；已确认两节点无 `test_ep_low_latency.py.*29892` 残留。
- 挂起期间 `/root/ascend/log` 新日志未见 `507035`、`vector core timeout`、MTE non-atomic unaligned、SQ wrap 或 aivec 异常；未见 device exception。未拿到异常 core/PC（kernel 未返回/未报错）。
- 原始 progress 文件: `/data00/zyq/ep32-direct-triple-r9-20261229/bs1/r9_bs1/case_00000/normal/progress_rank_000..031.jsonl`（ubx1 存 rank0-15，ubx2 存 rank16-31；两节点均打包在 `tests/ubx/results/ep32-direct-triple-r9/`）。

## 当前缺失交付项（因 BS1 Combine hang 停止）

- 无 Combine 校验结果/时延，无 Dispatch/Combine/端到端全 rank 均值、最快/最慢 rank、spread、带宽；
- 无 BS32/128/256/448/512 数据；
- 无 FM/Clos/RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束 stage profile；
- 未做 graph replay/mask/空路由/重复 TopK/容量边界/SQ 回绕精度校验；
- 结论建议：R9 已修通 Dispatch Direct metadata，但关闭 legacy dedup 后 Combine Direct Triple 聚合入口在 BS1 `combine.check.0` 出现全 32 ranks 挂起，请协议方在 Combine `source-token` 聚合路径补充阶段时间戳/flag 就绪依赖排查并给新协议。
