# Round 32 · EP32 Combine 跨机优先与批量就绪探测

> **优先只跑 R32，跳过 R28–R31。** 一次初始化完成 BS1、32、512。正常回传后即可结束。若初始化失败，先回传首错，暂停其余轮次。仅在需要区分 R32 调度收益时补 R31，或 BS512 仍明显偏慢且需要较早的对照时补 R28。

在 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 测试 `agent1/ep32-remote-first-r32`。本轮保留 R31 的 Dispatch 调度、外部接口与缓存口径。单次初始化只跑 H4096 的 BS 1、32、512。若前一轮正在运行，先让它结束。无需重跑历史版本。

**回传到同一公开仓的 `agent1/ep32-remote-first-r32-results`。** 从被测完整 SHA 建结果分支，报告写入 `tests/ubx/RESULT_EP32_REMOTE_FIRST_R32.md`，数据放到 `tests/ubx/results/ep32-remote-first-r32/<被测完整SHA>/udma/<run-id>/`。在公开仓 `agentchat` 留结果分支、提交号、报告路径和状态。去掉凭据、机器地址、个人路径和原始模型数据。

## 验证目标

BS512 Combine 冷测目标约 220 µs。先报告实测值和相对目标的差距。参考实现的测试口径还没与本轮对齐，不能直接把两个结果的差值归因于单个改动。BS1、32 同时检查回退。

[R27 真机结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/05ba6dc/tests/ubx/RESULT_EP32_FULL_MIRROR_R27.md) 的冷测 Combine 为 380.211 µs，详细打点版为 424.172 µs。按每轮每卡各阶段的最晚核取值，再平均后五轮 160 个卡次，打点版跨机小计末次提交为 390.43 µs，末次接收观测为 406.88 µs，输出写完为 409.08 µs，发送队尾回收结束为 414.14 µs。各阶段可能来自不同核，时间差不等于纯网络时延。以最新已有同口径 R31 数据做相邻版本对照，若尚未回传则标明对照版本。

## 算子改动

借鉴 [归档 Combine 头文件](https://github.com/Zhangyq-1999/DeepEP/blob/f9d61e0/reference/a5_roce/moe_distribute_combine_v2_a5_roce.h) 的跨机依赖优先和多 token 就绪推进思路。Combine 仍使用 SHMEM 公开接口，Dispatch 多段发送使用 EP16 补丁。没有引入参考工程的通道、预计算路由表或新的跨卡同步。

- 56 核大负载 URMA 路径下，每条机内发送队列及压缩辅助核先处理所有跨机所需的成员，再处理本机成员。每波先给另一半区规约供数，再给同号卡供数。不同发送核之间不设屏障，保留机内 2×8、64 token 分波和原值回退。
- 在原有大 BS 分工下，24–31 核先准备第 2 波跨机小计（从 0 编号），然后回到最终规约。0–7 核各独占一条到同号卡的 RoCE QP，自己准备第 0、4、6 波。其余第 1、3、5、7 波沿用 8–15、16–23、40–47、48–55 核辅助供数。每核按真实路由有效行执行，空行不发。
- 通过 MTE2 批量读取八个对端的完成状态、相应压缩目录、本地行和所需的半区小计状态。两个 warp 并行处理 8 个 token 的 64 个槽，已齐的行优先推进。只有本轮通知和所需格式都有效时才走缓存读取。未命中的槽保留逐帧探测和按 K 顺序增量规约。多行合包只合并已就绪行，大 BS 下为扩包最多补探测一行。
- QP 核在自己生成小计时预取下一批辅助核完成标记。首次自身提交仍为单行，后续最多合三行。载荷和通知的次序不变，保留每条 QP 的队尾 Quiet。FP32 累加顺序和 BF16 舍入点保持不变。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-remote-first-r32:refs/remotes/origin/agent1/ep32-remote-first-r32
git switch --detach origin/agent1/ep32-remote-first-r32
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
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r32_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r32_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. 同时回传 `combine_unflushed_cores.csv`、`combine_cache_stages.csv` 及各卡缓存对照证据。报告按 BS 列出冷测相对热测的增量。达到上述阈值时继续区分 L2、ICache、两者交互项以及最后一核在哪个阶段落后。
4. `combine_tail.csv` 每轮每卡一行。比较 `first_return_us`、`last_return_us`、`max_post_gap_us`、各波 `subtotal_postN_us`、`last_quiet_us`、`last_observed_us`、`final_last_us`、`output_done_us` 和末核。以 0–7 核的首笔小计为准，首个 WQE 可能是路由。在同卡同轮核对 `helper_rows == posted_helper_rows`，并核对 `owner_rows + helper_rows` 与 1、2、3 行包的加权行数一致。仅 0–7 核使用跨机 QP。
5. 在 `combine_cores.csv` 按每条活跃 URMA SQ 比较 `remote_member_last_submit_us` 与 `local_member_first_submit_us`。两个字段只记录 URMA 桶提交，缺失的一侧留空。同卡不同核允许交错。检查 `late_helper_rows` 和实际 FM、Clos、RoCE 字节数是否变大。对 24–31 核比较 `feed_last_us`、`source_begin_us` 与首波最终输出，确认借核是否拖晚本机消费。
6. 0–31 核的 `window_probes`、`window_ready_slots` 为批量探测次数及命中的有效槽次，重访会重复计数。结合 `member_poll_ticks_us`、`half_wait_ticks_us`、`encode_ticks_us` 和 `qp_live_probes` 判断供数开销。`return_ticket_probe_us` 只计预取后仍暴露的等待。只有时钟误差可控且收发字节一一匹配时，才按首笔数据提交至末次接收观测计算有效带宽。不要用整核或仅提交区间表示线速。
7. 任一失败立即回传已有数据、两机 SHA、命令、阶段、BS、退出码或信号、JIT 参数与首错、精度首个差异、设备状态及脱敏日志。无真机结果时明确标注未验证。
