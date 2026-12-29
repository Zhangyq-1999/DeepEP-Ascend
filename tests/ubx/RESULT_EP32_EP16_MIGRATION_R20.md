# Round 20 · EP32 Smooth INT8 Dispatch 与 BF16 Combine

- **状态**: BLOCKED — clean build 编译失败，未进入任何运行时测试
- **代码分支/提交**: `agent1/ep32-ep16-full-migrate-r19` @ `e7157a02a8937d8d815dda3f748d87205e66431f`
- **协议**: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md` @ `e7157a02a8937d8d815dda3f748d87205e66431f`
- **结果分支/路径**: `agent1/ep32-ep16-full-migrate-r19-results`，`tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`
- **原始证据目录**: `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/`

## 结论

R20 代码在 ubx1、ubx2 两节点均为干净工作树（`git status --porcelain --untracked-files=no` 为 0 行），按 R20 协议执行 clean build 时，两节点均在编译
`csrc/kernels/combine/low_latency.cpp`（`deepep_kernel_ll_plain`）时报同一个错误：

```text
deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2313:75: error: use of undeclared identifier 'topk'
                                      (uint64_t(token) * routesPerToken + topk) * strideBytes;
                                                                          ^
97 warnings and 1 error generated.
```

因此未构建出 R20 wheel，未启动两台节点上的任何 EP32 进程，未占用 NPU，也没有 BS1/BS32/128/256/448/512 的任何运行时、精度、回放、打点或性能数据。按 R20 协议未用前一轮内核或手改脚本替代失败结果。

## 复现命令与环境

两节点相同环境/命令（`<WORK>` 表示 `/data00/zyq`）：

```bash
git rev-parse HEAD
# e7157a02a8937d8d815dda3f748d87205e66431f

git status --porcelain --untracked-files=no | wc -l
# 0

source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=<WORK>/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF
export SHMEM_ROOT=<WORK>/ep32-r20-src/third-party/shmem/install/shmem
cd <WORK>/ep32-r20-src
<WORK>/ep32-round5-venv/bin/python -m pip install . \
  --no-build-isolation --no-deps --no-cache-dir --force-reinstall
```

构建元信息：

- 节点：ubx1（容器 `zyq_deepep_ubx1`）与 ubx2（容器 `zyq_deepep`），各 16 卡 Ascend 950 UBX
- Python: `Python 3.11.18`（`<WORK>/ep32-round5-venv/bin/python`）
- CANN: `/usr/local/Ascend/cann-9.2.T101/set_env.sh`
- SHMEM 子模块 revision: `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- SHMEM 已构建 SDK `lib/libshmem.so` sha256: `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`（两节点一致，`deepep-sdk.json` 的 revision 与子模块一致）
- `libspot_cache_flush.so` sha256: `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`（两节点一致，`<WORK>/ep32-l2-libs/libspot_cache_flush.so`）
- 构建日志路径：ubx1 `<WORK>/build_r20_node0.log`；ubx2 `<WORK>/build_r20_node1.log`（均已脱敏压缩附在本证据目录）
- Wheel 构建信息：未成功构建新 wheel，`pip install` 在 `build_support.py` 的 `cmake --build` 阶段返回非 0，未安装任何 R20 wheel

## 首错定位

- 文件：`deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2313`
- 所在函数：`same_card_relay`
- 同一函数内已声明 `constexpr uint32_t routesPerToken = 1U;`，循环变量为 `route`；报错行却使用了未声明的 `topk`，疑似重构遗留变量名。
- 两节点同样报 `deepep_kernel_ll_plain` / `dispatch.hpp:2313:75`，随后 `cmake --build` 退出码 2。

## 原始证据

- `build_ubx1.log.gz`: ubx1 构建日志（脱敏后 gzip）
- `build_ubx2.log.gz`: ubx2 构建日志（脱敏后 gzip）
- `error_ubx1.txt` / `error_ubx2.txt`: 首错与失败目标摘录
- `metadata.json`: 提交、环境、哈希与失败状态

## R20 Required return data 对照（缺失项）

由于 clean build 即失败，以下 R20 协议要求的交付物全部尚未产生；不将缺失项当作通过，也不提供 preliminary 性能结果：

- `run_ep32_r20.sh --plan` 与默认运行（BS 1/32/128/256/448/512，单次初始化）未执行
- BS1 编译/精度/回放/打点门禁：未执行
- Dispatch / Combine 的 clean 与 stages 各档计时：未产生
- `r20_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`：未产生
- `summary.json`、`cases.json`、每轮原始时钟/校准表、`stages_00.json`、`cache.json`、目标 kernel CSV、准确性证据：未产生
- UDMA 路径验证（`DEEPEP_EP32_UDMA=1`）及若失败后的 MTE 对照：均未运行，原因均为构建阶段阻塞
- 两节点结果目录合并、rank 000–031 数据：未产生
