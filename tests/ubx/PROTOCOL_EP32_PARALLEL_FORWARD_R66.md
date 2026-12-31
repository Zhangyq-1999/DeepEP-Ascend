# EP32 R66 · Dispatch 32 核双槽转发、按需读取 Count 和 56 核接收

从 [R65 1c1dc0f](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/1c1dc0fb6cb35384851b2285b78433bcf77e943c) 继续。只测公开仓 [agent1/ep32-parallel-forward-r66](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-parallel-forward-r66)。默认一次初始化，依次跑 **BS32、64、128**。每档都做 Dispatch 和 Combine 的精度、clean 与 stages。无需传 BS 参数，原来的 `--mid` 也使用这三档。只测冷缓存口径。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-parallel-forward-r66-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_PARALLEL_FORWARD_R66.md`，归档放在 `tests/ubx/results/ep32-parallel-forward-r66/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 回传 8910b5d 后的 Dispatch 专项复测

首轮 `d7c540d` 的 BS512 在主机校验直返位图时失败。每个 256 位记录的低半区和高半区分别对应两个接收核，原校验却按 28 核交替读取。修订只改测试和启动器，保留原有精度检查。按原路由模拟，32 张卡的首个错位都和失败记录一致，仍需设备复测确认。

两机按下方运行环境准备，执行 `bash tests/ubx/run_ep32_r20.sh --dispatch-only 512 32 64 128`。这一次只跑此命令，先验证 BS512，再采 BS32、64、128。保留干净工作树，无需手改驱动。每点精度通过后依次采 Dispatch clean 和 stages。按上方地址回传，保留逐卡逐轮的原始计时、时钟及缓存记录、stages、fold 校验和失败快照。此模式不需要 Combine 文件，也不统计 D+C。默认联合测试命令不变。

中间三档按每卡每轮最后退出的核，列出该核转发结束、首批建表、首次载荷就绪和最后输出时刻。另列 0–7 核的跨机提交，8–15 核的对端 Count 展开，以及镜像头等待和 fold 写出。请附实际发包字节、接收批次数、输出连续段数，保留全部原始字段。不要把不同核上的最大时刻直接相减。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。三个档位均使用参考表的时延。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 32 | <36.417 | <39.341 |
| 64 | <43.988 | <50.679 |
| 128 | <62.450 | <72.535 |

## 改动与验证重点

[早期 PR 全量结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/13a8756/tests/ubx/RESULT_EP32_PR117_H4096_SWEEP.md) 对应 `621167b`。Dispatch 在 BS1 到 128 持续慢于目标，BS32、64、128 的差距分别为 5.10、15.85、25.89 µs。R63 修正版的 BS32 接收核在 123/160 个卡次最后退出。不同轮次的打点只用于定位，在同轮 clean 上判定收益。

| BS | Dispatch 对照目标，µs | 早期 PR，µs | R63 修正版，µs |
|---:|---:|---:|---:|
| 32 | 36.417 | 41.520 | 39.697 |
| 64 | 43.988 | 59.834 | 未测 |
| 128 | 62.450 | 88.336 | 未测 |

本次测 R66 分支最新提交，记录被测完整 SHA。请重新拉取，`db57cef` 及以前的 28 核转发版不能替代本轮结果。旧版 `8349782` 及以前的 `prefix_helper_rows` 预期已失效。重新构建两端的 wheel，Dispatch 和 Combine 使用同一套内部位图布局。H4096、E640 的本卡有效 BS 在 16–128 时启用以下接收分工。小于 16 或大于 128 的来源沿用各自的分工，不等长时长来源仍按原有条带通知推进。

1. 跨机沿用同号卡 8 条 RoCE QP，每条 SQ 仍由一个核提交。机内展开由 0–27 和 36–39 号核共同执行，按 token 下标分配，每核步长 32。后四核在量化和本地 Count 发送后加入转发，不提交跨机 WQE。本机预量化结果和对端到达的 token 各占一个 UB 槽，按就绪推进。发起当前载荷搬运后预读下一行的就绪标记。`fanout_prefetches` 统计有行可处理且已提前发出下一次探测的循环次数。等长三档每卡每轮应有 `strided_cores=32`，`strided_rows` 分别为 32、64、128。记录 `strided_first_seen_us` 和 `strided_last_issue_us`，前者是首次观测到对端行尾标记，后者是末次转发发射时刻。`peer_before_local_end` 统计探测时本核仍有本机任务的对端行数。
2. 28–35、40–55 号核先进入接收阶段，其中 28–32 号核负责 E640 的五组 Count 发布。其余核完成分配的转发或计划生成后独立加入接收写出，不等待其他发送核。检查 `rx_cores=56`、实际非空核数 `rx_active`、逐核任务分布。normal 无 mask 时每轮 32 卡的 `rx_rows` 之和应为 `32 × BS × 8`，单卡行数由路由决定。
3. 每核只等到能定位自身输出行的连续 Count 前缀，发布计数的核还要覆盖自己负责的区间。后续到达的组追加到待处理行，退出前仍处理完全部有效行。E640 共 5 组。在 `dispatch_cores.csv` 核对首次建表时的 `rx_initial_groups`（1–5）。`rx_early_rows` 表示本核尚未纳入全部组就取得的就绪行数。该值可能为零，也不能据此推断全卡最后一条 Count 的物理到达时刻。
4. 复用原 16 项 UB 空间，分成两组 8 项，在消费当前批时预读下一批标记。有多少就绪行就处理多少。回传 `rx_prefetch_batches`、`rx_grouped_rows`、`rx_write_runs` 和 `rx_output_dma_saved`。最后一项按连续写出减少的四种输出发射次数估算。检查专家输出、scale、三元组、重复目的卡和 fold。
5. BS64、128 每条带各有 8、16 行。转发后一次紧凑读取该条带的路由头，发给机内配对卡，同时复用这批头生成 Combine 索引。BS32 沿用单个原子数据包内的索引。双槽末次发送和独立 Count 写出共用一次本核缓冲区复用等待。比较 `fold_issue_max_us`，并检查所有来源的权重和槽位。
6. 本卡命中时，接收端通过 4 B 索引直接读取本机预量化帧或跨机接收帧。每个有效 K 槽各写一个索引。检查本卡重复命中时的激活、scale、三元组和下一次回放的标记清理。`self_frame_rows` 按来源和 token 去重统计省掉的本卡整帧写入次数。H4096 每帧 4608 B，同卡多槽原来就有后续索引，因此净减少的本地写入字节为 `self_frame_rows × (4608 − 4)`。FM、Clos、RoCE 字节数不计这笔节省。
7. 在 `dispatch_boundary.csv` 对照 `paired_route_seen_us`、`pair_count_forward_us`、`prefix_ready_us`、`tasks_built_us`。用计数发布核的末次 `recv_count_end_us` 对照首批建表时间，区分 Count 发布与接收核读到前缀的时刻。比较 0–7、8–15、16–27 和 36–39 号核的转发量及最晚发射时间，确认转发更均衡且首批接收没有被借核推迟。按卡、轮锁定最后退出的核，只在同核上作差，区分发送、等待、接收消费和末次写回。给出 BS32→64 和 BS64→128 的 clean 增量，参考增量分别为 7.571 和 18.462 µs。

## 测试顺序与失败处理

启动器在每台机器的独立空目录安装本次 `EP32_WHEEL`，隔离 JIT 缓存，启动前逐一核对 9 份实际 JIT 与启动头文件。各 worker 显式从独立目录导入，复用已有的跨 rank 配置核对。**不要在共享 venv 上覆盖安装，也不要只设置 PYTHONPATH 后绕过启动器**。出现 wheel 不匹配或导入路径错误立即回传两端构建、启动日志和文件哈希。若使用 `/tmp` 禁止加载动态库，请将 `TMPDIR` 指向本机允许加载动态库的目录。

三档验收按以下顺序执行，完成后立即进入下一个 BS。

1. 先跑 Dispatch 原有精度检查，包括四个来源长度、路由、FP32 权重、量化结果和零系数恢复。通过后立即采集 Dispatch clean 并写入 `case_*/normal/dispatch_result.json`，再采集 stages 并更新该文件。每次图回放的输出都按原标准验收。
2. 然后用已通过校验的真实 Dispatch 输出检查 Combine。通过后采集 Combine clean 和 stages，独立写入 `combine_result.json`。Combine 失败时保留 Dispatch 性能。
3. 如果 Dispatch 精度失败，保留原始差异，跳过该项性能。脚本按同一份路由和输入独立构造、校验 Combine 所需张量，再跑 Combine 精度和性能。此项标记为 `combine_input=isolated`，只用于单算子诊断，不能计入 D+C 或宣称联调通过。
4. 主机精度断言经所有 rank 确认后只影响对应项。所选档位跑完后有任何失败，整体为 `partial`，保存结果后返回非零。不要删除部分结果。设备超时、JIT 失败、通信异常等导致无法安全继续时，停止该进程组并立即回传已落盘文件和首个报错。
5. 回传 `case_*/normal/` 下的 `progress_rank_*.jsonl`、`dispatch_result.json`、`combine_result.json`、`result.json` 和所有失败快照。Dispatch 失败时对比 `dispatch_failure_rank_*.json` 中原始与一次非计时打点复现的四个来源，逐项报告来源 rank、长度、首行 10 个字和打点包头摘要。若 Combine 失败，回传 `combine_failure_rank_*.json`，比较两次输出非零数及各核 final_tokens。诊断重放不作为性能样本。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-parallel-forward-r66:refs/remotes/origin/agent1/ep32-parallel-forward-r66
git switch --detach origin/agent1/ep32-parallel-forward-r66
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
python -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir "$WHL"
wheels=("$WHL"/*.whl)
test "${#wheels[@]}" -eq 1
export EP32_WHEEL="${wheels[0]}"
sha256sum "$EP32_WHEEL"
export PYTHON="$(command -v python)"
bash tests/ubx/run_ep32_r20.sh --plan
rc=0
bash tests/ubx/run_ep32_r20.sh || rc=$?
echo "R66 runner exit=$rc"
(exit "$rc")
```

默认单次初始化按照 BS 32、64、128 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 两机分别核对 Combine 入口

跑完后把本机启动日志中 `EP32 wheel=... root=...` 的 root 目录赋给 `RUN_ROOT`。在计时外执行以下命令。保留输出及对应的 `kernel.asc`、`meta.json` 和对象哈希。若未命中，保留各项已完成数据并标明通用入口，勿通过编译参数强开专用宏。

```bash
python3 - "${RUN_ROOT:?}/jit" <<'PYCODE'
import hashlib, re, sys
from pathlib import Path

modes = set()
for path in sorted(Path(sys.argv[1]).rglob("combine_put.*/kernel.asc")):
    source = path.read_text()
    match = re.search(r"CombinePut<8, 4096, 8, 640, (\d+), false, true, (true|false)>", source)
    folded = "#define DEEPEP_EP32_FOLDED 1" in source.splitlines()
    print(path.parent.name, match.groups() if match else "unexpected template", "folded", folded,
          "source_sha256", hashlib.sha256(path.read_bytes()).hexdigest())
    if match and folded:
        modes.add(match[2])
if modes != {"false", "true"}:
    raise SystemExit("Missing folded clean or stages JIT source")
PYCODE
```

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。本轮目录内先设置局部 .gitattributes，内容为 `* -text -eol`，再添加归档文件。提交后用 git archive 导出到空目录，在归档根目录执行 `sha256sum -c SHA256SUMS`，避免换行转换改变 CSV 哈希。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r66_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。默认三档包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r66_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_boundary.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。核对三档均使用同号卡 RoCE 及机内 UBMem 直接展开。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。分档报告各活跃 QP 的首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
