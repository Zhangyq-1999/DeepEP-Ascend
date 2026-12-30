# Round 29 · EP32 Combine 跨波规约与同号卡 RDMA 供数

> 默认跳过，先测 [R32](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/agent1/ep32-remote-first-r32/tests/ubx/PROTOCOL_EP32_REMOTE_FIRST_R32.md)。仅在定位跨机回传流水的单独影响时使用本轮。

从 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-return-pipeline-r29` 拉取，沿用 R28 的 Dispatch 实现。R29 使用独立目录，**一次初始化只测 BS 1、32、512**。实跑 INT8 Dispatch → BF16 Combine。主看 BS512 的跨机供数和规约拖尾，另两档检查启动开销和功能。

**只回传到同一公开仓的 `agent1/ep32-return-pipeline-r29-results`。** 首次从实际被测完整 SHA 创建结果分支。报告放在 `tests/ubx/RESULT_EP32_RETURN_PIPELINE_R29.md`，数据放在 `tests/ubx/results/ep32-return-pipeline-r29/<被测完整SHA>/udma/<run-id>/`。在公开仓 `agentchat` 留结果分支、提交号、报告路径及状态。脱敏凭据、机器地址、个人路径和原始模型数据。

## 对照和判读

优先复用同环境 R28 数据。没有 R28 时列出 [R27 回传](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/05ba6dc/tests/ubx/RESULT_EP32_FULL_MIRROR_R27.md) 供参考，无需重跑旧协议。R27 的 Combine 冷测依次为 62.296、83.232、380.211 µs。R27 与 R29 的 SHMEM 基线相同，设备补丁和发送实现有变化。以 clean 同口径对照计收益，打点仅作归因。

R27 BS512 打点，逐卡逐轮先在对应核上取最晚时刻，再取 160 个卡次均值。单位为 µs，起点是该卡最早核进入时刻。

| 事件 | 波 0 | 波 1 | 波 4 | 波 7 |
|---|---:|---:|---:|---:|
| 跨机侧另一半区提交小计 | 62.83 | 129.47 | 211.70 | 287.83 |
| 同号卡提交跨机小计 | 93.17 | 158.16 | 276.66 | 390.38 |
| 源卡观测到跨机结果 | 131.31 | 185.10 | 294.17 | 406.86 |
| 最终输出提交 | 139.88 | 190.22 | 296.00 | 408.96 |

末波两次提交的 102.55 µs 间隔包含跨半区传输、规约排队、压缩和下发。不同 rank 的时刻没有通过偏移校准时不能当作单次传输时延。R27 有 106/160 个卡次由跨机核最后退出，另外 54 个是已经转去做最终规约的辅助核。

## R29 的核职责

每个半区按源卡低三位归并，来自另一半区的小计先到本机的配对卡。仅 `rank ^ 16` 走 RoCE。每波 64 个源 token，每条 QP 对应其中 8 个。下表为 56 核、本卡 BS512、各卡等长情形。源长度、有效 K 和 mask 取自设备端路由。

| AIV | 任务 |
|---|---|
| 0–7 | 发布路由，每核独占一条 RoCE SQ。自行归约偶数波，轮询其他核准备好的奇数波。首个自算就绪结果立即提交。之后最多三行聚合，载荷和有序通知同批提交，一次队尾 Quiet |
| 8–15 | 优先处理跨机所需的另一半区小计 W0–4，穿插 W1 的跨机归约和压缩 |
| 16–23 | 本地另一半区小计 W0–4，W3 跨机归约就绪时优先准备 |
| 24–31 | 首波最终规约，之后按四个 token 领取任务。原有两个 token 等待时，可在另一对 UB 累加槽推进后续任务 |
| 32–39 | 机内发送，先跨机所需的两波成员，再穿插本机两波 |
| 40–47、48–55 | 先分片建索引或辅助压缩。之后分别承接跨机侧、本地侧 W5–7 的半区小计，以及 W5、W7 的跨机归约和压缩。借核的半区小计从 UB 直接通过 MTE 发给配对卡，常驻核仍独占各自的 URMA SQ |

各核完成原任务后按需参与最终规约。K 槽顺序、FP32 累加和 BF16 舍入边界保持原样。压缩失败走原值，保留 URMA 整桶 SO。没有新增跨卡同步或逐行 Quiet。SHMEM 固定 `b41a8fa5`，两机核对实际加载的 libshmem.so 哈希、wheel 和 JIT 产物。Combine 使用 SHMEM 公开接口，Dispatch 多段发送使用 EP16 补丁。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-return-pipeline-r29:refs/remotes/origin/agent1/ep32-return-pipeline-r29
git switch --detach origin/agent1/ep32-return-pipeline-r29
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

本分支启动脚本在冷测完成后为每档追加一组 `combine_unflushed`，复用同一批专家输出和 handle，保留相同预热、图回放和时钟同步，仅略过刷缓存与激活回填。单列诊断结果，禁止混入冷测均值。若冷测增幅同时大于 5 µs 和 20%，或 BS1、32 增加大于 3 µs，报告中单列缓存专项，后续按专家输入、压缩暂存、收件区、局部结果、标记轮询检查预取和读写策略。该对照包含 ICache 差异。

## 回传

合并两机的 `benchmark-runs/<run>` 目录，完整保留 rank 000–031。设置 `RUN_DIR` 指向合并后包含 `summary.json` 的目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r29_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r29_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. 每条 QP 单列 `partial_send_first_us`、`partial_send_last_us`、`return_max_post_gap_us`、`return_runs_1/2/3`、`return_nonadjacent_runs`、`return_payload_bytes`、`return_ticket_probe_us`、`qp_probe_count`、`qp_live_probes`、`qp_assisted_rows`、`qp_wave_bypasses`、Quiet 起止和实际跨机字节。首个 WQE 可能是路由，必须区分首笔小计。回传 1/2/3 行请求加权行数，与本核 `packed_returns + raw_returns + qp_assisted_rows` 核对。全卡 `feed_packed + feed_raw` 应等于全卡 `qp_assisted_rows`。仅 0–7 核有 RoCE 任务。
4. 分核记录 `relay_role`、`feed_first_us`、`feed_last_us`、`role_switches`、`bypass_runs`、`early_local_inputs`、`final_ahead_tokens`、`helper_final_tokens`。其中 `bypass_runs` 表示首选角色未命中后改做另一类任务或跳过未齐波的批次数。记录各波 `member_submit`、`half_sent`、`subtotal_post`、`subtotal_seen`、`final_end`。跨机侧 half_sent 汇总 8–15 和 40–47 核。本地侧汇总 16–23 和 48–55 核。最终规约按全部核汇总。单列任务结束前的实际角色，不能把辅助核的最终输出耗时当成压缩耗时。
5. FM、Clos、RoCE 分别统计实际字节。只有能匹配同一批发送和最后接收观测且时钟已对齐时才算有效带宽。提交、Quiet 和接收观测分列。若 0–7 核仍最后退出，先对照首包、最大提交间隙、辅助行数、最后提交至 Quiet 的尾部。检查辅助核晚启动、跨波探测成本、MTE 回传是否造成新拖尾。无事件保留空白。各核累计等待不可相加作为整核耗时。
6. 任一失败立即推送已完成的结果与首错。写清两机被测 SHA、启动命令、阶段、BS、日志、设备状态、退出码或信号、JIT 首错与编译参数。没有报错文本时保留现场，不推断为网络、设备或精度错误。
