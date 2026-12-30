# Round 31 · EP32 短条带的跨机小计合包

> 可选对照。先测 [R32](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/agent1/ep32-remote-first-r32/tests/ubx/PROTOCOL_EP32_REMOTE_FIRST_R32.md)，需要单独评估 R32 跨机优先调度时再补本轮。

从 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 拉取 `agent1/ep32-short-runs-r31`。基于 R30 的路由缓存方案，保持 Dispatch、量化、2×8 机内规约、八条同号卡 RoCE QP 和缓存策略不变。一次初始化只跑 H4096 的 BS 1、32、512。若有 R30 回传可直接复用。

**只向同一公开仓的 `agent1/ep32-short-runs-r31-results` 回传**。首次从被测完整 SHA 建结果分支，报告放到 `tests/ubx/RESULT_EP32_SHORT_RUNS_R31.md`，数据放到 `tests/ubx/results/ep32-short-runs-r31/<被测完整SHA>/udma/<run-id>/`。在公开仓 `agentchat` 留结果分支、提交号、报告路径和状态。去掉凭据、机器地址、个人路径、原始模型数据。

## 依据与改动

[R27](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/05ba6dc/tests/ubx/RESULT_EP32_FULL_MIRROR_R27.md) 的 BS32 冷测 Combine 为 83.232 µs。后五轮 32 卡共 1,280 个发送核样本，5,115 行跨机结果全为单行原值，合包次数为 0。含路由体和路由通知共 12,790 个 RoCE 请求。逐卡先取八核最晚值再平均，首笔小计提交 42.24 µs，末笔提交 55.58 µs，末次 Quiet 结束 82.49 µs。每次发送的回收与传输有重叠，不能将整个区间视为合包收益。

原来按源 token 交错分配时，QP0 负责 0、8、16、24，返回区也相隔八行，发送端直接禁止合包。R31 保持 token 分配，只将返回载荷和对应通知按 QP 连续排列。归属、半区小计、最终输出地址、K 顺序和 FP32 累加均保持不变。数据直接生成到最终暂存槽，源卡利用已有包头读取物理偏移，通知改为一次连续读取。首个结果立即提交，后续沿用已有选择逻辑，只合并已就绪的两行或三行，缺失行不阻塞提交。无额外搬运、跨核同步或中途 Quiet。

以 BS32 且四行都有效为例，每条 QP 原来要提交四个返回包。若第一行发出后其余三行就绪，可以降为两个包，每包依然包含数据和有序通知。路由另计。有效载荷量不变，收益取决于就绪分布、提交间隔和末次到达。BS1 的隐藏维分片和 BS512 的既有载荷布局保持不变。两档用于检查公共代码变动和连续通知读取对性能的影响。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-short-runs-r31:refs/remotes/origin/agent1/ep32-short-runs-r31
git switch --detach origin/agent1/ep32-short-runs-r31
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
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r31_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r31_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. 同时回传 `combine_unflushed_cores.csv`、`combine_cache_stages.csv` 及各卡缓存对照证据。报告按 BS 列出冷测相对热测的增量。达到上述阈值时继续区分 L2、ICache、两者交互项以及最后一核在哪个阶段落后。
4. 重点检查 BS32 每卡每条 QP 的 `return_runs_1`、`return_runs_2`、`return_runs_3`、`return_nonadjacent_runs`、`return_payload_bytes`、`rdma_packets`。包数取三项之和，行数取三项分别乘 1、2、3 后相加。在该档无跨波借核，行数应等于 `packed_returns + raw_returns`。每个有效条带的路由为两个请求，每个返回包另计两个请求。比较 R30、R31 的真实包数和有效行数。无需人为构造全齐路由。
5. 比较 `partial_send_first_us`、`partial_send_last_us`、`return_max_post_gap_us`、`remote_ready_first_us`、`remote_ready_last_us`、Quiet 起止、末核和整核时延。分清提前发出的第一包和后续合包，尤其检查合包是否推迟后续结果。FM、Clos、RoCE 分开报实际字节。只有同一批数据、收发时钟误差足够小才计算首笔提交到末次接收观测的带宽。打点和 clean 分开统计，以 clean 为准。
6. 任一失败立即推送已完成的数据和首错。写清两机 SHA、命令、阶段、BS、退出码或信号、JIT 参数与首错、精度首个差异、设备状态和脱敏日志。无设备结果时明确标注未验证。
