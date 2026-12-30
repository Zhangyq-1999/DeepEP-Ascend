# Round 53 修复复测 · EP32 Dispatch 目录轮询与 Combine 翻页事件

**请从本分支最新提交重新构建两机 wheel，复测 BS1、32、512。** [首次结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/83308a2df212e908802f6d56df3f215624a763a4/tests/ubx/RESULT_EP32_DISPATCH_STREAM_R53.md)对应 `a2223f1`。该提交和仅改目标的 `56b75da` 都未包含本次修复。请在原结果分支追加新报告段和新 SHA 目录，保留首次失败的归档。

Dispatch 恢复 `fade436` 的调度。Combine 保留 R53 的单行发送、分核、双页预取、双行规约和跨机回传，只给路由页单独分配 MTE2→V 事件。先验证 BS512 第一次 Combine 能否返回并通过数值检查，再用长短路径打点确认收发流水。

本轮只测 [公开仓的 agent1/ep32-dispatch-stream-r53](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-dispatch-stream-r53)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓续写结果分支 `agent1/ep32-dispatch-stream-r53-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_DISPATCH_STREAM_R53.md`，归档放在 `tests/ubx/results/ep32-dispatch-stream-r53/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。BS512 Combine 的新目标为严格低于 200 µs，其余五项目标沿用原参考表。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <200.000 |


## 测试重点

沿用 H4096、E640、K8、容量 512、双机 32 卡。两端实际使用的分支、完整 SHA、wheel 和 JIT 头文件均须可追溯。只测 BS1、32、512。

- 旧版 BS512 在第一次 `combine.check.0` 发生 507034。路由页与 3 个输入槽共用的事件 0 存在重入风险。按旧版路径重建路由，BS512 有 1,629 处潜在冲突，BS1 和 BS32 为零。复测前不认定根因已证实。确认下发的 Combine 头文件使用事件 3 同步路由页，保留专家行事件 0–2。没有增加同步次数。
- 如果仍超时，回传首错、各 rank 的 progress 记录、对应的 Combine JIT kernel.o、构建参数、kernel 起始地址及各异常核 PC，尽量附带同 SHA 的行号反汇编。仅提供本次故障定位所需、可公开的脱敏文件。先停止故障进程组，不用旧算子成绩填补缺项。
- 短路径由原有的跨机条带核直接展开。每个核根据对端目录的真实长度处理本条带，先发布半区元数据再发专家数据。大 BS 沿用分阶段预量化和 URMA。
- 依赖当前 HNS 1825 单次连续 WRITE 内的有序可见性。不同 QP 独立探测。任何一行对应的最后一个 512 B 包必须在该行全部数据可读后才可见。此条件无法满足时请回报环境差异。

## 逐项对照和回传

主对照用[独立参考版 R52 的结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/1b18c16176318f4df4161b6387135df8accea023/tests/ubx/RESULT_EP32_PAIR_REFERENCE_R52.md)。原始数据按实测 SHA fade436 复算。下表为后五轮 clean 全卡均值，单位 µs。BS512 另跟踪 R32 Dispatch 171.073 µs。性能以 clean 判定，阶段耗时来自独立的 stages，勿相加或跨口径相减。

| BS | Dispatch R52 | Combine R52 | Combine 七项版 |
|---:|---:|---:|---:|
| 1 | 32.8014 | 37.7048 | 45.8967 |
| 32 | 42.9283 | 43.8032 | 58.2165 |
| 512 | 171.9900 | 246.4946 | 255.2666 |

### Dispatch

| BS | 激活 QP | 目录 QP | 每卡跨机 WRITE | 跨机字节 | 首次 R53 Dispatch µs | 首次 R53 Combine µs |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 2 | 5120 | 39.3197 | 34.2468 |
| 32 | 8 | 1 | 9 | 148992 | 44.4266 | 44.3604 |
| 512 | 8 | 0 | 48 | 2386176 | 171.9859 | 首次检查超时 |

- 对比 `route_first_post_us`、`paired_route_seen_us`、`pair_count_forward_us`、`receive_count_end_us`、`prefix_ready_us`、`rx_last_output_us` 和收尾核。按每轮每卡先取该阶段最晚观测，再平均。首次 BS1 目录最晚观测和前缀最晚就绪分别为 24.92 和 33.51 µs，R52 为 18.67 和 26.42 µs。BS32 同样关注计数就绪及此后到最后输出的间隔。
- 复测已撤回 24 个辅助核的并行目录探测，不再产生旧版 `remote_row_*` 字段。按真实四来源 fold、专家行和 8 个原生条带核的打点核对覆盖。
- 每卡每轮选取 `rx_last_output_us` 最晚的接收核，报告该核的 `receive_buffers_ready_us`、`first_packet_ready_us`、`rx_last_ready_us`、轮询与消费累计时间，并分别统计 52–55 核成为最晚核的次数。R52 七项版 BS32 最晚输出均值 41.20 µs，其中轮询累计约 6.95 µs。核对前缀恢复后是否仍有尾部等待。

### Combine

- BS1 在专家行、两个半区、跨机规约和最终输出能放进互不重叠的核时拆分任务。核对跨机首笔、半区到达、最终输出核开始及结束。R52 的首笔为 21.988 µs，160 个卡次全部由核 0 收尾。
- BS32 重点看压缩输入就绪、双行规约比例和最后一笔跨机提交。R52 首末提交为 18.858 和 24.435 µs。机内对端按核及 rank 错开，保留跨机优先。两页分别预取并比较轮次，首帧带长度，检查全部实际帧。只融合按 K 顺序已就绪且帧数相同的两份压缩输入，一起还原两份帧尾并完成两次寄存器累加。不同帧数、原值和单输入按原顺序处理。FP32 加权和累加顺序不变。
- BS512 在 32 个跨机规约核和 24 个机内发送核完成各自任务后，按核号轮转分摊本机半区小计，每核负责 9 或 10 个候选 token。无全核汇合。R52 的 48–55 核每核平均做 29.7 个有效本地小计，32–47 核平均 14.9 个。两组开始最终规约的均值分别为 210.2 和 186.2 µs。在 160 个卡次中，48–55 核最后退出 130 次。每卡末核时间减去 0–47 核的最晚结束时刻，均值为 12.836 µs。这个差值只反映打点版可见的尾部，执行负载重新分配后需要重新测量。请按 0–31、32–47、48–55 核分别统计 `local_half_begin_us`、`local_half_end_us`、`source_begin_us`、`remote_ready_last_us`、`output_done_us`、`end_us`、最后退出次数和各卡差距。跨机角色的 `partial_end_us` 仍指该核跨机规约结束。
- 仍是一条同号卡 WRITE 回传一个 token。首包立即提交。其余包最多暂挂一个，下一任务能推进时先下发独立输入搬运再提交上一包。下一任务没就绪或队列扫描到尾立即提交。无需等其他 token 到齐。通过 `posts_after_prefetch` 统计在下一任务发起读取后提交的次数，不能当成实际重叠时间。每卡次数不超过 `return_wqes - return_qps`。记录 `fused_pairs` 和 `single_inputs`。参与双行规约的占比按 2 × fused_pairs / (2 × fused_pairs + single_inputs) 算，单成员透传除外。双行计算不合并 WQE。
- R52 BS512 首笔、25%、50%、75%、末笔为 34.804、99.620、119.102、138.055、169.722 µs。记录末笔所属 QP 的初次准备时刻、准备间隙总和、累计准备、累计提交，基线各为 77.832、45.547、27.558、18.786 µs。按 rank 与 rank ^ 16 配对，接收观测含轮询和 K 前缀依赖，不能当成物理到达。重点看规约并行是否拖慢供数。精度失败请保留首个差异的 rank、token、K、所属半区、输入状态和两机执行记录。

### 核对机内负载及 UB 驻留

- 小任务的发送核只有一行时，三元组和专家数据连续发起读取，压缩与解析目的地址重叠。只有一个待处理任务时，轮询直接更新剩余 K 掩码。观察 BS1 的 `push_begin_us` 至首个成员提交、首个跨机提交至末次输出。各核时刻统一按本卡首核起点计算。
- 当本卡行数超过发送核数乘每卡专家数时，按 Dispatch 的累计计数分别划分跨机所需行和本机行，双页预取三元组。BS512 典型 24 核分担跨机所需行，32–47 核还承担本机行，48–55 核可提前做半区规约。两阶段均使用机内 MTE，只有规约完成的跨机回传走 RoCE。每组对比 `remote_member_last_submit_us`、`local_member_first_submit_us`、`push_end_us` 和小计完成时刻。逐卡核对发送总行数和实际专家行数，空桶可以没有提交时间。
- FP32 存储量按实际可用 UB 决定。H4096 且 UB 为 240 KiB 时，单核可驻留 10 份累加结果。任务超过容量时保留两个交替暂存槽，其他位置仍允许增量规约。统计 `partial_spills`、`fused_pairs` 和各核的等待时间，确认规约提前后没有延误同号卡回传。

### 参考结果的可比范围

grid-lock H4096、E640 的 BS1、32、512 均衡路由 Combine 均值为 30.069、39.061、204.679 µs，历史路由为 30.056、39.213、223.787 µs。归档采用 16 ms 的门控、100 轮取后 50 轮，未做精度验收。只用于观察差距，R53 按上表目标和原来的 normal 冷测口径执行，不追加其他负载。参考运行记录是 V3，通用包对象与各 BS 的实际静态对象不同。若测试机还保留原 grid-lock 文件，请一并记录各 BS 的 Combine 静态对象 SHA、对应选择的 tiling key 和实际通信模式，缺失时注明。无需重跑参考实验。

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
git fetch origin refs/heads/agent1/ep32-dispatch-stream-r53:refs/remotes/origin/agent1/ep32-dispatch-stream-r53
git switch --detach origin/agent1/ep32-dispatch-stream-r53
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
echo "R53 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r53_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r53_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
