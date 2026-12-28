# EP32 Direct Triple R9 (1e1cd93) BS1: Dispatch check passed, Combine check.0 hang on all 32 ranks

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R9.md`（`agent1/ep32-latest-ep16-migrate`, commit `965ee4d`，code `1e1cd93f599f33c1b318b0e450999241f3d4f901`）
- 结果文档（协议指定）: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R9.md`
- 结果目录: `tests/ubx/results/ep32-direct-triple-r9/`
- 结论: **R9 修复已使 BS1 `dispatch.check` 在全部 32 ranks 通过；随后 `combine.check.0` 在全部 32 ranks 开始后挂起 >141s，无返回、无设备异常/超时错误**。已按协议先只跑 BS1，失败后停止，未跑 BS32/128/256/448/512，无时延/profiling 数据。

## 构建与环境

- 两节点使用新独立工作目录 `/data00/zyq/ep32-r9-src`，由 `git archive 1e1cd93` 导出；按仓库 `tests/ubx/build_all.sh` 同等环境 clean build：
  - `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`
  - Python `/data00/zyq/ep32-round5-venv/bin/python`
  - `DEEPEP_NPU_ARCH=Ascend950`, `SHMEM_ROOT=/data00/zyq/ep32-r9-src/third-party/shmem/install/shmem`
  - `rm -rf build && python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`
- 源码哈希（两节点一致）：
  - `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` `3cdaa248fcfc3ea87d00cf02d908e599f1c01f242bbb5c52613b07becf1a43f3`
  - `csrc/kernels/combine/low_latency.cpp` `d5c51edd954966d4a808017f47eb232c3b3b58980abcadb9bcef0589814999f5`
  - 可执行 harness 副本 `tests/elastic/test_ep_low_latency.py` `3158cdda930883f7fe6702c8501e2fcac28c6062effce1aa40e70f86aad90344`（既有带 `--stage-profile`/cache 控制的 overlay，唯一改动为同步 R9 语义去掉 `types[i] != 1` 校验，改为 `if not valid:`）
- Wheel（两节点分别构建）：
  - ubx1: `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4852959, sha256 `59cbdd39ce047b007e4b56c0f6690b27d08eb755b379b922881d1078295f55ae`
  - ubx2: size 4852958, sha256 `e04f0149893d2d272787929e5377fc6353acfa27ea861994a8dd2686d55dc770`
  - 构建日志：`build-node0.log.gz`, `build-node1.log.gz`

## 唯一 JIT/设备 kernel 缓存与哈希

- 使用实际被 DeepJIT 识别的环境变量 `EP_JIT_CACHE_DIR` 和 `DJ_JIT_CACHE_DIR`，两节点均指向全新唯一目录 `/data00/zyq/r9-jit-cache-1798487342`；`TMPDIR=/data00/zyq/r9-tmp-1798487342`。运行后目录内生成全新 kernel；未复用 R7/R8 或历史 kernel。
- R9 新 JIT kernel（两节点一致）：
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`（R7 为 `205749...`，已更换）
  - `combine_put.10d17e281c8e775a504af4360094da13/kernel.o` sha256 `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
- 已加载库：
  - `libdeepep_kernels.so` 两节点同 sha `59b17753284b9be8b87769fa85d31d3716ce55b94afd8e0b5377399f11057cf4`（R7 为 `56660d...`，包含 R9 `low_latency.cpp` 改动）
  - `libshmem.so` 两节点同 sha `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C.cpython-311-x86_64-linux-gnu.so`: ubx1 `cd8f6ff9121cc699f2cc887282d97ca42870e65b5f1f0cab6cd3f5c78f3c9647`; ubx2 `7a834015d36e1247615529df7fde8b19efa3744f0a8230beaac271672de7470f`（两节点各自构建的 wheel 加载各自 `_C`）

## 运行命令与时间线

- 运行脚本：两节点 `/data00/zyq/run_r9_node.sh`（sha256 `1ee9bac15dea3b71fe369e9192724e35aba880611bb8a0564c9d878fc3292178`），参数：EP32、16 rank/host、Shared Smooth INT8 Dispatch、BF16 Combine、H4096/E640/K8/normal、BS1、StaticKernel on/SuperKernel off/ACL Graph on、L2 flush + 有效专家激活预取 + 64 KiB NOP ICache flush + clock align、warmup 5/measured 10/tail 5、master `29892`、shmem `29893`、每 NPU 单进程。
- 实际启动：`2026-12-28 19:49:02Z`（CST 03:49:02），独占运行（启动前 ubx1/ubx2 均 16/16 NPU 空闲且无其他 `test_ep`/`spawn_main` 进程，运行期无 >16 python 冲突）。
- `prepare`：`19:51:24Z`；`dispatch.check`：`19:51:24Z`；`combine.check.0`：`19:51:34Z`（32/32 ranks 均记录）。
- Dispatch 检查全部 32 ranks 通过并进入 `combine.check.0`，无 `AssertionError`；之后 `combine.check.0` 无任何返回或下一 phase 记录。
- 等待到 `19:53:55Z`（CST 03:53:55，已挂起 141s）仍无进展，主动终止本轮自进程并保留结果；`rc0=143 rc1=143`。两节点已确认无 `test_ep_low_latency.py.*29892` 残留。
- 期间检查 `/root/ascend/log` 近 10 分钟日志，无 `507035`、`vector core timeout`、MTE 非原子对齐或 SQ 回绕错误；进程停止前无设备异常输出。`npu-smi`/容器中未见错误事件。

## 缺失交付项（因 BS1 Combine hang 停止）

- 无 Combine 校验结果/时延，无 Dispatch/Combine/端到端全 rank 均值、最快/最慢 rank、spread、带宽；
- 无 BS32/128/256/448/512 数据；
- 无 FM/Clos/RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束 stage profile；
- 未做 graph replay/mask/空路由/重复 TopK/容量边界/SQ 回绕精度校验；
- 未生成 `summary.csv`/case 结果 JSON（`case_00000/normal/progress_rank_*.jsonl` 停留在 `combine.check.0`）。
- 原始结果与日志：`results/node0.log.gz`, `results/node1.log.gz`, `results/ubx1-bs1.tar.gz`, `results/ubx2-bs1.tar.gz`, `results/build-node0.log.gz`, `results/build-node1.log.gz`。
