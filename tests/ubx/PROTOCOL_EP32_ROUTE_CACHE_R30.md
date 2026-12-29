# Round 30 · EP32 Combine 路由提交与冷启动定位

> 默认跳过，先测 [R32](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/agent1/ep32-remote-first-r32/tests/ubx/PROTOCOL_EP32_REMOTE_FIRST_R32.md)。仅在定位路由缓存的单独影响时使用本轮。

从 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 拉取 `agent1/ep32-route-cache-r30`，沿用 R29 的回传流水。一次初始化，只测 H4096、BS 1、32、512。

**只回传至该公开仓的 `agent1/ep32-route-cache-r30-results`**。首次从实际被测完整 SHA 建结果分支。报告放在 `tests/ubx/RESULT_EP32_ROUTE_CACHE_R30.md`，数据放在 `tests/ubx/results/ep32-route-cache-r30/<被测完整SHA>/udma/<run-id>/`。在公开仓 `agentchat` 留结果分支、提交号、报告路径和状态。脱敏机器地址、个人路径、凭据和原始模型数据。

## 为什么跑这一轮

[R27 回传](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/05ba6dc/tests/ubx/RESULT_EP32_FULL_MIRROR_R27.md) 中，BS1、32 的冷测分别多 4.442、6.261 µs，均超过小 BS 的 3 µs 触发线。冷测同时包含 L2 和 ICache 刷新，现有结果不足以将差值归因于其中一项。

| BS | clean 冷测 | clean 不刷 | 路由提交 | 收到对端路由 | 跨机小计末次提交 | Quiet 结束 | Quiet 结束至最后一核退出 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 62.296 | 57.854 | 7.97 | 25.05 | 38.30 | 62.02 | 0.20 |
| 32 | 83.232 | 76.971 | 8.91 | 26.42 | 55.58 | 82.49 | 0.19 |

单位 µs。阶段来自 R27 冷测打点，按每卡最早核进入计时，每个事件先取该卡 0–7 核中最晚时刻，再对后五轮 160 个卡次取均值。两档各 160/160 个卡次由跨机发送核收尾。Quiet 包含未完成传输的等待，不可直接当成可删除的开销。clean 与打点独立采集，禁止直接相减。

## 本轮改动

- 跨机同号卡八个 QP 各自将路由体和有序通知合为一批。先在本地路由写回时准备首个请求，等路由体和通知在 GM 可见后一起提交。空条带只发通知。有效条带少一次独立提交，字节数和请求数不变，仍然只有一次队尾 Quiet。
- 专家输入保留正常缓存与有效激活预取。机内压缩暂存、跨机回传暂存和就绪后读取的成员、半区小计及跨机小计使用正常 L2 策略。探测的通知、目录和帧标记仍绕过 L2。沿用 R29 的三槽供数、跨波规约、双缓冲和 FP32 顺序。Dispatch 未改，机内不分流到 RoCE。
- 复用同环境 R29 作为整体对照。R30 的提交和缓存策略同时改变，不能单独将整核差异归因给其中一项。先看相同 R30 二进制下的缓存对照和时间线。不得用未验证数据替换基线。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-route-cache-r30:refs/remotes/origin/agent1/ep32-route-cache-r30
git switch --detach origin/agent1/ep32-route-cache-r30
git rev-parse HEAD
unset EP32_LINK_PROBE_LIB
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
git -C third-party/shmem rev-parse HEAD
git submodule status third-party/shmem
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
python -m pip install -r requirements-build.txt
unset SHMEM_ROOT
python scripts/build_shmem.py --rebuild
export SHMEM_ROOT="$PWD/third-party/shmem/install/shmem"
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
sha256sum third-party/patches/shmem-ep16-udma.patch "$SHMEM_ROOT/lib/libshmem.so"
WHL="$(mktemp -d)"
python -m pip wheel . --no-build-isolation --no-deps --wheel-dir "$WHL"
sha256sum "$WHL"/*.whl
python -m pip install --force-reinstall --no-deps "$WHL"/*.whl
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512
bash tests/ubx/run_ep32_r20.sh 1 32 512
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 缓存对照

脚本自动执行。三档都采集上述默认冷测的 Dispatch 和 Combine clean、stages，随后用相同的 expert 输出、路由和 handle 补充 Combine 对照。对照保留同步、精度检查、图回放与采样轮数，单独归档。

| 模式 | 适用 BS | L2 刷新及有效激活回填 | 64 KiB NOP | 用途 |
|---|---|---|---|---|
| clean、stages | 1、32、512 | 开 | 开 | 验收与分阶段定位 |
| unflushed | 1、32、512 | 关 | 关 | 同版本热测 |
| stages_unflushed | 1、32 | 关 | 关 | 对比冷测打点 |
| l2_only | 1、32 | 开 | 关 | 单独测 L2 流程 |
| icache_only | 1、32 | 关 | 开 | 单独测指令刷新 |

只有冷测 clean 用作正式性能数据。对照模式的名字表示执行了哪些准备动作，不保证硬件的实际命中率。每档冷测比不刷增加同时超过 5 µs 和 20%，或 BS1、32 增加超过 3 µs 时，在报告中单列缓存问题。不要重跑老版本。

## 回传

合并两机的 `benchmark-runs/<run>` 目录，完整保留 rank 000–031。设置 `RUN_DIR` 指向合并后包含 `summary.json` 的目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r30_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r30_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. **另附 `combine_unflushed_cores.csv` 与 `combine_cache_stages.csv`**。后者预期 640 行，按 BS、rank、轮次和缓存模式各一行。保留对应各卡的 `stages/unflushed/`、`l2_only/`、`icache_only/` 目录证据。热测没有 cache.json，单项刷新要保留 cache.json。保留热测及单项刷新精度检查结果。
4. 报告按 BS 列出 `combine_cache.csv` 中各项耗时和差值。`interaction_us` 等于冷测减去两次单项再加热测，受测量噪声影响。分冷热报告末核分布、路由提交和接收时刻、第一笔及最末跨机小计提交、最后退出 Quiet 的 QP 在 Quiet 内的时长及其结束后剩余耗时。`latest_*` 是各事件在八核中的最大值，`last_qp_*` 是同一条最晚完成 Quiet 的队列。分开比较冷测与热测分布，不能将两次 capture 当成一次流水。
5. BS512 单列八条队列实际字节、提交间隙、聚合行数、辅助压缩行数、跨波推进次数和最终规约拖尾。按 R29 的分核口径分别统计 FM、Clos、RoCE。只有首笔提交和最后接收观测同一批且已做时钟校准时才计算有效带宽。跨卡阶段耗时不可相加。
6. 任一失败立即推送已完成的数据和首错。写清两机 SHA、命令、阶段、BS、退出码或信号、JIT 参数与首错、精度首个差异、设备状态和脱敏日志。无设备结果时明确标注未验证。
