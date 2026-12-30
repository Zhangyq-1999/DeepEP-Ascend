# Round 56 · EP32 小 BS 的计数通知、机内转发和 BF16 原值流水

优先分析 BS1 和 BS32。BS512 用于检查大包路径是否回退，并定位早期跨机供数。以 [R55 的 6649757](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/66497571995628c6bc57a79ebaeeb40f94479400) 为父版本。若 R55 已在跑，保留该轮，结束后直接启动本轮。已有历史值无需重测。

本轮只测 [公开仓的 agent1/ep32-short-overlap-r56](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-short-overlap-r56)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-short-overlap-r56-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_SHORT_OVERLAP_R56.md`，归档放在 `tests/ubx/results/ep32-short-overlap-r56/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。BS512 Combine 的新目标为严格低于 200 µs，其余五项目标沿用原参考表。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <200.000 |

## 本轮要验证的问题

### 对照与验收

复用 [R54 的原始回传](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/02e55b8a8b0259ba4bd6e2101facc827201eac11/tests/ubx/RESULT_EP32_COMBINE_PIPELINE_R54.md)，实测代码为 347e1331。下表是按最后五轮每轮 32 卡重算的 clean 均值，单位 µs。逐项回传 R56 减 R54 的差值。如果 R55 有相同条件的有效数据，再给出 R56 减 R55。各阶段来自独立打点，整核收益看 clean。每个小 BS 同时调整了多个环节，一次测量无法单独归因。

| BS | Dispatch R54 | Combine R54 | 激活 QP | 目录 QP | Dispatch 跨机 WRITE/卡 | Dispatch 跨机 B/卡 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.6620 | 34.0082 | 1 | 1 | 2 | 5120 |
| 32 | 43.1157 | 43.4018 | 8 | 1 | 9 | 148992 |
| 512 | 172.4884 | 201.2590 | 8 | 0 | 48 | 2386176 |

### Dispatch

1. 单行量化核在路由直方图之前预读激活。短条带复用首条路由记录的空余 32 B，SIMT 填好生产者票据。镜像核复用尾部探测完成后的 UB 槽写好长度。两个位置分别由 MTE3 保证数据先于通知写出，减少标量等待。跨机报文数不变。检查量化结束、第一笔和最后一笔提交、最晚目录观测、计数转发和条带到达。
2. BS1 有 153/160 个卡次由接收核收尾。按每轮每卡输出最晚的接收核统计，R54 平均在 26.17 µs 得到前缀，27.99 µs 建完任务，29.79 µs 看到输入，31.78 µs 提交输出。本轮每组将前五个输出位置编码到已有的 32 B 前缀通知中。若接收核只有一个任务且该位置命中，直接取得源槽和偏移。其他位置仍查完整前缀。成对接收路径只读取本次有效的探测结果，保留 GM 清理。
3. 逐卡回传 `dispatch_tail.csv` 的 `inline_prefix_rows`，按 `dispatch_cores.csv` 检查最晚输出核是否命中。通知内直接取得时，`prefix_loaded_us` 记录位置可用时刻。核对四个来源的 fold、重复目标专家和空前缀组。每轮比较 `prefix_ready_us`、`tasks_built_us`、`first_packet_ready_us`、`rx_last_ready_us`、`rx_last_output_us` 和末核角色。
4. BS32 的 R54 有 121/160 个卡次由接收核收尾，39 次由展开核收尾。最晚机内转发提交约 35.64 µs，最晚输出核在 40.52 µs 看到末包，41.26 µs 提交输出。保留 R55 的中点和尾行联合探测。8–15 核按 `prefix_fanout_lanes`、`prefix_fanout_rows`、`prefix_fanout_first_us`、`prefix_fanout_last_us` 汇总前半段提前转发，区分整段直接就绪与前半先发。BS32 每卡提前 0–16 行，BS1 和 512 应为 0。

### Combine

- BS1、32 的短行优先走原值机内传输。四个来源都短且每个发送核最多分到 64 行时，直接在原输入槽处理每个 512 B 帧末的 8 B，将被占用的原字保存到末帧。逐帧检查轮次，按原 K 顺序做 FP32 累加。等长原值输入可双行融合。极端集中路由保留原有压缩路径。
- 短半区多成员规约的 BF16 输出直接写到发送槽。BS1 的同号卡回传同样省去编码和长度判断。BS32 跨机多成员小计仍压缩，单成员可沿用收到的原包。H4096 原值行共 17 帧即 8704 B，记录实际增加的机内及跨机字节。重点验证缩短编码与等待能否补偿多发的字节。检查原值和压缩混用、单成员透传与权重只乘一次。
- 每个 rank 先取负责最后一笔跨机提交的核，记录 `short_owner_ready_us`、`short_half_ready_us`、准备和编码等待。R54 BS1、32 跨机成员最晚机内提交分别为 6.31、11.39 µs，最后发送核的依赖就绪观测为 15.27、21.35 µs。以下为所有发送核合并的提交进度，观察项来自同轮接收卡 `rank ^ 16`，各档 160 个样本。

| BS | 首次提交 | 25% 行 | 50% 行 | 75% 行 | 末次提交 | 配对卡末次观测 | 配对卡结束 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 20.28 | 20.28 | 20.28 | 20.28 | 20.28 | 33.60 | 34.81 |
| 32 | 19.59 | 21.71 | 22.49 | 23.06 | 24.94 | 42.41 | 43.64 |
| 512 | 26.39 | 81.46 | 104.21 | 121.67 | 149.61 | 197.84 | 199.73 |

- BS512 保留 24 个发送核、32 个规约回传核、R55 的页内 64 token 分波、压缩和就绪即发。R54 首笔到前四分之一行提交用了 55.07 µs，最后提交到配对卡末次观测间隔 48.23 µs，包含在途数据及探测延迟，接收观测后约 1.89 µs 收尾。R54 所有活跃 QP 首次提交完成均值 72.58 µs。按每卡 25 GB/s 连续消耗的模型估计，平均缺口 25.664 µs，其中 25.657 µs 在前 25% 行。模型没有观测网卡空闲，不能把缺口直接当作可节省时间。对照 `roce_supply.csv` 的 `model_idle_to_rows25_us` 和 `model_idle_after_rows25_us`，跨过 25% 行的提交之前的缺口计入前段。按 rank%16 的 0–3、4–7、8–11、12–15 汇报四组进度及慢卡。按轮次关联 `roce_supply.csv` 的 `last_post_us` 和配对卡 `combine_tail.csv` 的 `last_observed_us`。各卡以本地核入口为时间原点，需注明启动偏差，切勿用本卡的 `last_return_us` 充当对端接收。
- 逐卡核对 scatter 的 `member_rows` 之和与有效专家行数。分开统计 `raw_members`、`packed_members`、`raw_returns`、`packed_returns`、`fused_pairs`、`single_inputs`。参与双行规约占比为 2 × fused_pairs / (2 × fused_pairs + single_inputs)，跳过分母为零的样本。首笔立即提交，下一任务可发起输入读取时最多暂挂一包。记录 `posts_after_prefetch`，该计数不等于重叠时长。

如出现异常，保留实际 kernel.o、编译选项、异常核 PC、核函数起始地址、进度 JSONL 及首错。数值差异记录首个 token、K、源 rank、四个 fold 及对应专家行。回传前脱敏。

### 参考结果的可比范围

grid-lock H4096、E640 的 BS1、32、512 均衡路由 Combine 均值为 30.069、39.061、204.679 µs，历史路由为 30.056、39.213、223.787 µs。归档采用 16 ms 的门控、100 轮取后 50 轮，未做精度验收。只用于观察差距，R56 按上表目标和原来的 normal 冷测口径执行，不追加其他负载。参考运行记录是 V3，通用包对象与各 BS 的实际静态对象不同。若测试机还保留原 grid-lock 文件，请一并记录各 BS 的 Combine 静态对象 SHA、对应选择的 tiling key 和实际通信模式，缺失时注明。无需重跑参考实验。

### 通信前提与验证范围

保留 HNS 1825、SHMEM NBI PUT、双 bank、固定 normal 路由、同流同序回放和测项之间既有的全卡输出验收。每个有效帧的尾标和该帧的 payload 需要满足同帧可见性，跨帧逐个核对。不同 QP 之间不假定有序。SHMEM 自动回收处理队列空间，时钟同步不证明 DMA 已经结束。三档固定输入每对同号卡都有双向贡献，下一轮推进依赖对端先消费上一轮。两张 tail 表的 `explicit_roce_quiets` 应为 0。禁止在未完成时释放源区。本次不覆盖任意单向流量、跨轮路由突变、异步多流或异常退出。

## 测试顺序与失败处理

启动器在每台机器的独立空目录安装本次 `EP32_WHEEL`，隔离 JIT 缓存，启动前逐一核对 9 份实际 JIT 与启动头文件。各 worker 显式从独立目录导入，复用已有的跨 rank 配置核对。**不要在共享 venv 上覆盖安装，也不要只设置 PYTHONPATH 后绕过启动器**。出现 wheel 不匹配或导入路径错误立即回传两端构建、启动日志和文件哈希。若使用 `/tmp` 禁止加载动态库，请将 `TMPDIR` 指向本机允许加载动态库的目录。

每个 BS 均按以下顺序执行，完成后立即进入下一个 BS。

1. 先跑 Dispatch 原有精度检查，包括四个来源长度、路由、FP32 权重、量化结果和零系数恢复。通过后立即采集 Dispatch clean 并写入 `case_*/normal/dispatch_result.json`，再采集 stages 并更新该文件。每次图回放的输出都按原标准验收。
2. 然后用已通过校验的真实 Dispatch 输出检查 Combine。通过后采集 Combine clean 和 stages，独立写入 `combine_result.json`。Combine 失败时保留 Dispatch 性能。
3. 如果 Dispatch 精度失败，保留原始差异，跳过该项性能。脚本按同一份路由和输入独立构造、校验 Combine 所需张量，再跑 Combine 精度和性能。此项标记为 `combine_input=isolated`，只用于单算子诊断，不能计入 D+C 或宣称联调通过。
4. 主机精度断言经所有 rank 确认后只影响对应项。三档跑完后有任何失败，整体为 `partial`，保存结果后返回非零。不要删除部分结果。设备超时、JIT 失败、通信异常等导致无法安全继续时，停止该进程组并立即回传已落盘文件和首个报错。
5. 回传 `case_*/normal/` 下的 `progress_rank_*.jsonl`、`dispatch_result.json`、`combine_result.json`、`result.json` 和所有失败快照。Dispatch 失败时对比 `dispatch_failure_rank_*.json` 中原始与一次非计时打点复现的四个来源，逐项报告来源 rank、长度、首行 10 个字和打点包头摘要。若 Combine 失败，回传 `combine_failure_rank_*.json`，比较两次输出非零数及各核 final_tokens。诊断重放不作为性能样本。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-short-overlap-r56:refs/remotes/origin/agent1/ep32-short-overlap-r56
git switch --detach origin/agent1/ep32-short-overlap-r56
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
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512
rc=0
bash tests/ubx/run_ep32_r20.sh 1 32 512 || rc=$?
echo "R56 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r56_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r56_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
