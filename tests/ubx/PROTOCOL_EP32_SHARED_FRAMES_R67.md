# EP32 R67 · Dispatch 共享激活帧与按专家区间接收

基于 [R66 c0a4772](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/c0a47725b0d4797b5b4bc1ffb01e23322b2289a4)。只测公开仓 [agent1/ep32-shared-frames-r67](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-shared-frames-r67)。默认一次初始化，依次跑 **BS32、64、128**。每档都做 Dispatch 和 Combine 的精度、clean 与 stages。无需传 BS 参数，原来的 `--mid` 也使用这三档。只测冷缓存口径。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-shared-frames-r67-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_SHARED_FRAMES_R67.md`，归档放在 `tests/ubx/results/ep32-shared-frames-r67/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## BS32 首轮故障复测

[首轮报告](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/fd9cca976fa285c929d352182e14fff8d6732d07/tests/ubx/RESULT_EP32_SHARED_FRAMES_R67.md) 对应旧提交 `2609016`。重编本分支最新提交的 wheel，使用空 JIT 目录。延续本次 Dispatch 单测队列，构建和环境设置同下文，把最后的运行命令改为 `bash tests/ubx/run_ep32_r20.sh --dispatch-only`。两机一次初始化，BS32 首次精度和回放通过后继续 BS64、128，保留三档 clean 和 stages。单测只报告 Dispatch，原有 D+C 验收仍用默认命令。

故障版本给 SIMT 传入 UB 偏移 0，设备将它视作有效地址，误写 MTE2 正在加载的任务表。修复后连续接收路径的 SIMT 只初始化待处理索引。复测需确认 32 个 rank 都通过 `dispatch.check`，保留实际加载的提交、头文件哈希和每档进度文件。若再次遇到设备异常，请保留首个异常的 `pc start`、`current`、`mte error info`、对应 Dispatch JIT 源码及对象 SHA256 和脱敏日志，按实际 SHA 追加到原结果分支。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。三个档位均使用参考表的时延。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 32 | <36.417 | <39.341 |
| 64 | <43.988 | <50.679 |
| 128 | <62.450 | <72.535 |

## 本轮改动与回传重点

[R66 实测](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/8910b5dda8d64432c038c5cf055fdf70460b1785/tests/ubx/RESULT_EP32_R66_DISPATCH.md) 的 Dispatch clean 三档分别为 45.484、58.112、83.669 µs。[参考数据](https://github.com/Zhangyq-1999/DeepEP/tree/186a7be9b93e29a8b2cfd25dec219ab5f8b4a1de/experiments/ep32_reference_dispatch) 分别为 39.875、46.655、63.789 µs，参考统计窗口和运行口径不同。R67 合并以下改动，先看合计效果。R66 缺少这三档的完整 stages，不能将两版时差分摊到各项修改。

- 共享帧按源卡、token 定址。每个目标卡只需一份激活，同卡多个专家从该帧展开，保留各自的原始 K 槽。转发卡命中本卡时直接读预量化 TX 或同号卡 RX。32 行分块并错开帧地址，复用原有窗口。H4096 每帧组包含 9 个 512 B 块，逐块校验本轮代号，允许多个消费者只读复用，省去按专家行清理就绪标记。
- SIMT 将命中位置压入原 Count 记录，常见分布每条记录最多内嵌 12 个位置。更密集的记录使用独立位图，避免截断。量化前不再逐段统计桶内序号。每组四个专家的发布核先发布行数，并行展开任务表。计算绝对行号只需前面各组的行数。共享帧路径每个接收核只读自己一组的发布标记，按连续输出区间取任务，保留预取并合并连续写出。混合长短来源保留各来源寻址规则。
- 0–7 核保留跨机 8 QP。0–27、36–39 核双槽交替推进两机激活，40–47 核接管对端目录的 Count 和主 fold，48–55 核负责本卡主 fold，28–32 核发布五组前缀。完成各自前序任务后 56 核参加接收。EP16、Combine、SHMEM 版本和对外接口不变。
- 当前共享帧针对容量 512、实际 BS16–128 的适配布局。三档只跑默认联合测试。确认每个有效卡次 `shared_frame_cores=56`、`mixed_frame_cores=0`，接收核 `rx_initial_groups=1`。核对 `frame_map_rows=rx_rows`、`strided_rows` 等于配对卡有效行数、`spill_quads` 和 `self_frame_rows`。这份 normal 路由的 CPU 重放未触发溢出。三档非本卡整帧行首地址的低 16 位取值平均由 1、2、2.75 种变为 113.22、126.19、128 种。该统计不能证明硬件端口均衡。
- 请报告 `dispatch_boundary.csv`、`dispatch_tail.csv` 和逐核表中的跨机首末提交、`paired_route_seen_us`、`paired_count_end_us`、`direct_fanout_end_us`、`fold_issue_max_us` 及接收预取批数、`rx_grouped_rows`、`rx_write_runs`。估计减少的输出 DMA 指令数为 `4 × (rx_grouped_rows − rx_write_runs)`，不含取消清标记的次数。按每卡每轮最后退出的同一核追溯上一角色结束、前缀到齐、首批数据和最后输出。分别列出各组负载及最慢组。不同核的最大值不能相减当作耗时。若未命中预期路径，保留原始数据和实际 JIT 配置，勿强改宏。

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
git fetch origin refs/heads/agent1/ep32-shared-frames-r67:refs/remotes/origin/agent1/ep32-shared-frames-r67
git switch --detach origin/agent1/ep32-shared-frames-r67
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
echo "R67 runner exit=$rc"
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
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r67_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。默认三档包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r67_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_boundary.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。核对三档均使用同号卡 RoCE 及机内 UBMem 直接展开。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。分档报告各活跃 QP 的首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
