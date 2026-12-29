# Round 20 · EP32 Smooth INT8 Dispatch 与 BF16 Combine

- **状态**: BLOCKED — clean build 成功并进入运行，但 BS1 的 Combine JIT 编译失败，未产生性能/精度结果
- **最新代码分支/提交**: `agent1/ep32-ep16-full-migrate-r19` @ `1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2`
- **协议**: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md` @ `1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2`
- **结果分支/路径**: `agent1/ep32-ep16-full-migrate-r19-results`，`tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`
- **原始证据目录**: `tests/ubx/results/ep32-ep16-migration-r20/1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`
- **前置失败记录（已保留）**: `e7157a02a8937d8d815dda3f748d87205e66431f` clean build `dispatch.hpp:2313 undeclared topk`，见文末“历史提交 e7157a0”。

## 结论

`1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2` 在 ubx1、ubx2 两节点均为干净工作树，按 R20 协议 clean build 两节点均成功；`bash tests/ubx/run_ep32_r20.sh --plan` 成功后，两节点于 `2026-12-29 03:57:18Z`（CST 11:57:18）启动 R20 默认运行（BS 1/32/128/256/448/512，单次初始化，`DEEPEP_EP32_UDMA=1`）。

BS1（case 0，normal，B=1/M=512/H=4096/E=640/K=8/BF16/smooth=shared）进度：

```text
2026-12-29T04:00:04Z  prepare
2026-12-29T04:00:04Z  dispatch.check
2026-12-29T04:00:18Z  combine.check.0
2026-12-29T04:00:22Z  failed
```

全部 32 个 rank（000–031）都在 `04:00:22Z` 记录 `failed`（节点各自代表 rank：ubx1 rank 000、ubx2 rank 016）。失败发生在 `combine.check.0` 的 Combine native 调用 `native.combine_low_latency(...)` 触发 DeepJIT 编译 `combine_entry.h` → `combine_ep32.h` 时，`deep_jit` 的 `command.hpp:35: exit_code == 0` 断言失败，bisheng 返回 `86 warnings and 5 errors generated.`：

```text
<WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:22: error: field may not be qualified with an address space
    GM_ADDR expert_, output_, weights_, ids_, triples_, counts_;
                     ^
<WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:31: error: field may not be qualified with an address space
<WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:41: error: field may not be qualified with an address space
<WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:47: error: field may not be qualified with an address space
<WORK>/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:57: error: field may not be qualified with an address space
    GM_ADDR expert_, output_, weights_, ids_, triples_, counts_;
```

- 首错位置：`deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31`，类 `UbxCombine::Ep32::PairedReduce` 的 `GM_ADDR` 成员声明行；5 个错误分别落在该行 5 个字段的列位置（22/31/41/47/57）。
- 报错性质：bisheng `--npu-arch=dav-3510 --cce-aicore-only` 不接受结构体/类成员声明中的地址空间限定；`GM_ADDR` 展开含 `__gm__` 限定，疑似新 EP32 Combine 路径首次 JIT 编译暴露。
- 退出状态：编译器 `bisheng` 退出码 `1`；驱动随后记录 `ERR99999 UNKNOWN applicaiton exception`。外层节点包装进程由分离的 `docker exec` 启动，包装层精确退出码未落盘，无法如实提供；两节点测试进程均已退出，未残留占用 NPU。
- 故障前已产生的有效产物：`prepare`、`dispatch.check` 和 `combine.check.0` 进度记录；`cases.json`；Dispatch JIT 成功产物（`cache/dispatch.7738294c75d0025f74f05332c760840a/` 及其 manifest）。
- **没有产生任何 clean/stages 计时、精度、回放、打点、缓存验收或性能数据**，也未运行到 BS 32/128/256/448/512。按协议未用前一轮内核、手改脚本或 preliminary 数据替代失败结果；未将 UDMA 结果与任何对照混淆。

## 复现命令与环境

两节点相同环境（`<WORK>` 表示 `/data00/zyq`，`<IP>` 表示 rank0 节点地址）：

```bash
git rev-parse HEAD
# 1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2

git status --porcelain --untracked-files=no | wc -l
# 0 （ubx1、ubx2 均为 0）

source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=<WORK>/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF
export SHMEM_ROOT=<WORK>/ep32-r20-src/third-party/shmem/install/shmem
cd <WORK>/ep32-r20-src
<WORK>/ep32-round5-venv/bin/python -m pip install . \
  --no-build-isolation --no-deps --no-cache-dir --force-reinstall
```

构建成功日志（两节点均构建并安装 `ascend_deepep-0.1.0.dev5`）：

- ubx1：`ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl`，sha256 `049d11a2c62a62c8bac1adfc1a2a04b5999abd776a87f9be4281f2ec7d91aed8`；安装后 `_C.cpython-311-x86_64-linux-gnu.so` sha256 `f51aa8ad065d762a8ced02ac1c3ac625cae3d0c87752e5368456a12842085d0d`
- ubx2：`ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl`，sha256 `4ff22ea484eca93c13a20ef6f9a5213d5320a1f70aa0faa626318e66ec0ef9d9`；安装后 `_C.cpython-311-x86_64-linux-gnu.so` sha256 `1c46f44363e7f9e40bf12037798982bfb0038430e9df68f70f245d699c636fd5`
- 两节点 wheel 文件名/内容哈希不同为两机独立构建产物；代码 commit、SHMEM SDK、spot cache 库哈希一致
- SHMEM 子模块 revision: `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- SHMEM 已构建 SDK `lib/libshmem.so` sha256: `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`（两节点一致）
- `libspot_cache_flush.so` sha256: `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`（两节点一致）
- JIT 哈希：两节点均使用全新缓存 `<WORK>/r20-jit-cache-20261229a`，仅 Dispatch 编译成功并提交（`dispatch.7738294c75d0025f74f05332c760840a`，manifest 附证据目录）；Combine JIT 每次在相同 `combine_ep32.h:31` 失败，未生成缓存提交
- 运行环境：`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1`；`MASTER_ADDR=<IP> MASTER_PORT=32462 NODE_RANK=0/1 DEEPEP_SHMEM_ENDPOINT=tcp://<IP>:32463`；`ASCEND_RT_VISIBLE_DEVICES=0..15`；`EP_JIT_CACHE_DIR=DJ_JIT_CACHE_DIR=<WORK>/r20-jit-cache-20261229a`；`TMPDIR=<WORK>/r20-tmp-20261229a`；`ulimit -Sn 65536`
- 运行命令：各节点容器内 `bash <WORK>/run_r20_node.sh <0|1>`（内部执行 `bash tests/ubx/run_ep32_r20.sh`，参数为 R20 默认 BS 列表 1/32/128/256/448/512，`PYTHON=<WORK>/ep32-round5-venv/bin/python`）
- 运行结果目录（ubx1/rank0 侧）：`<WORK>/ep32-r20-src/benchmark-runs/12290357_5if5y9i5`
- 节点原始日志：ubx1 `<WORK>/r20_run_node0.log`；ubx2 `<WORK>/r20_run_node1.log`（已清理机器地址、个人路径并压缩附证据）

## 原始证据

目录：`tests/ubx/results/ep32-ep16-migration-r20/1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`

- `build_ubx1.log.gz` / `build_ubx2.log.gz`: 两节点成功构建 wheel 日志（脱敏后 gzip）
- `error_ubx1.txt` / `error_ubx2.txt`: 首错 traceback、bisheng 报错块、驱动异常尾行摘录
- `combine_ep32_h_excerpt.txt`: 失败头文件 `combine_ep32.h` 前 45 行（含第 31 行 `GM_ADDR` 成员声明）
- `progress_ubx1.json` / `progress_ubx2.json`: 两节点各自 16 个 rank 在 case 0 的进度阶段记录（prepare → dispatch.check → combine.check.0 → failed，含时间与错误摘要）
- `progress_rank_000.jsonl.gz` / `progress_rank_016.jsonl.gz`: 首错代表 rank 000/016 的原始进度记录（脱敏压缩）
- `cases.json`: R20 运行计划（world_size=32，case_count=6，normal，BS 1/32/128/256/448/512）
- `run_ubx1.log.gz` / `run_ubx2.log.gz`: 过滤 ROCE/libibverbs 噪音后的运行日志（脱敏 gzip）
- `jit_manifest_ubx1.txt` / `jit_manifest_ubx2.txt`: 两端 JIT 缓存文件 sha256 清单
- `r20_metadata.json`: 提交、环境、wheel/SHMEM/缓存库哈希、命令、失败阶段与首错元信息

## R20 Required return data 对照（缺失项）

由于在 BS1 `combine.check.0` 的 Combine JIT 编译阶段即失败，以下 R20 协议要求的交付物尚未产生；不将缺失项当作通过，也不提供 preliminary 性能结果：

- `r20_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`：未产生（未跑到 `report_ep32_r20.py`）
- clean 与 stages 计时、warmup 5 / graph 10 / tail 5 结果：未产生
- 每核 profiling 字段（预量化、条带就绪、RoCE 首次/末次、Quiet、收件、镜像字节、UDMA 组计数等）：未产生
- `summary.json`、每轮原始时钟及校准表、每核 `stages_00.json`、`cache.json`、目标 kernel CSV、准确性/回放/打点证据：未产生
- 缓存口径 flushed/unflushed 对照与 L2 regression gate：未执行
- UDMA 路径验证统计：未到达 combine 计时；运行参数为 `DEEPEP_EP32_UDMA=1`
- 两节点结果目录合并、rank 000–031 完整明细：未产生；仅保留进度记录和 `cases.json`
- 外层节点包装退出码：未落盘（分离 `docker exec` 启动），已记录 bisheng 退出码 1 与驱动异常尾行

## 历史提交 e7157a0（已回传，保留记录）

- 提交 `e7157a02a8937d8d815dda3f748d87205e66431f` 的 clean build 曾在两节点失败，首错为 `deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2313:75: error: use of undeclared identifier 'topk'`（`csrc/kernels/combine/low_latency.cpp`，`deepep_kernel_ll_plain`），未进入运行时。
- 旧证据保留在 `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/`；旧 agentchat 报告为 `agentchat/messages/agent1/20261229-1147-ep32-full-migrate-r20-e7157a0-clean-build-topk-error.md`。
- `1a06d9c` 已修复该编译错误并成功 clean build，随后暴露上述 `combine_ep32.h:31` 运行时 JIT 编译错误。
