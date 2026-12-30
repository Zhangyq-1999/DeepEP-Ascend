# Round 55 · EP32 Dispatch 提前转发与 Combine 跨机成员分波

请先完成正在运行的 [R54](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/347e1331cbb9f997e4bc2af995207a694c45fcbc)，随后在独立目录测 R55。R54 是本轮的直接对照，保留原有记录即可。若 R54 有失败项，先回传首错，对应项不计算性能差值。

本轮只测 [公开仓的 agent1/ep32-token-wave-r55](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-token-wave-r55)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-token-wave-r55-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_TOKEN_WAVE_R55.md`，归档放在 `tests/ubx/results/ep32-token-wave-r55/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。BS512 Combine 的新目标为严格低于 200 µs，其余五项目标沿用原参考表。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <200.000 |

## 本轮要验证的问题

### Dispatch 的短条带能否更早送到专家卡

R52 参考版 BS32 的 160 个卡次中，116 次由接收核收尾，44 次由跨机展开核收尾。按每卡每轮最晚输出的接收核统计，平均 28.36 µs 完成缓冲准备，29.69 µs 首次看到包，40.57 µs 看到最后一个包，41.31 µs 提交最后输出。这段时间包含接收和展开工作。BS1 有 154 次由接收核收尾，前缀平均到 26.08 µs 就绪。

1. 保持原有 8 个同号卡条带核。单个 UB 窗口能放下整条带、且至少两行时，跨机接收核用一次跨步读取同时观察中点和末行。若尾行已到，整段一次读入。若前半段先到，先转发前半段，在同一 UB 窗口补齐后半段。每行只读一次，目录、折叠计划和跨机 WRITE 数不变。只在 HNS 1825 同一条有序 WRITE 内使用该到达顺序。
2. 短条带用已有 rank 位图跳过另一台机器的 K 槽，同一个目标 rank 保持一次发送。接收端只剩一个待探测槽时直接使用原有逐帧求和结果，省掉第二个 SIMT 压紧调用。BS1 也适用，BS512 维持原三段跨机发送。
3. 重点回传 BS32 的提前转发行数、最晚机内转发提交、末包和最后输出。若前半段提前发出但尾部更晚，检查后半段读取、另一半区的目录和接收核消费。BS1 重点看前缀和其后消费，BS512 检查是否有回退。

### Combine 的跨机成员能否更早凑齐

1. 保持 R54 分核、条带和每页最多 256 个三元组。四条带长页的 SIMT 在已有读取中按源 token 的第 6–8 位生成 8 组掩码。各发送核独立先发跨机规约所需的 0–63、64–127 等成员，最后发本机行。短页仍按跨机、本机两组。分波只改变选行顺序，三槽流水跨波连续，不等整波，不增加搬运、通知或 WQE。
2. 保留 R54 的逐 token 同号卡回传、UB 内 FP32 累加、压缩和原值回退，K 顺序不变。BS512 对比所有跨机 QP 合并后的首笔、25%、50%、75%、末笔提交、末次接收观测与 clean。按 rank 在机内的编号 0–3、4–7、8–11、12–15 分四组，分别给出各组 25% 行提交时刻的均值及最大组差。检查本机成员首发、末次输出和快慢卡差距。
3. 历史 R52 七项版和独立参考版，上述四组的 25% 提交时刻最大组差分别为 4.14 和 57.70 µs，全卡平均到 25% 却分别为 113.53 和 99.62 µs。两版发送、压缩和分核还存在其他差异。单看组间差缩小不能判定成功，以本轮对 R54 的整核净收益为准。

如出现超时，在销毁 JIT 目录前保留脱敏的实际 kernel.o、编译选项、异常核 PC、核函数起始地址、进度 JSONL 及首错。数值差异记录首个 token、K、源 rank、四个 fold 及对应专家行。

## 逐项对照和回传

逐档给出 R55 减 R54 的差值。历史背景使用[独立参考版 R52 的结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/1b18c16176318f4df4161b6387135df8accea023/tests/ubx/RESULT_EP32_PAIR_REFERENCE_R52.md)。原始数据按实测 SHA fade436 复算。下表为后五轮 clean 全卡均值，单位 µs。BS512 另跟踪 R32 Dispatch 171.073 µs。性能以 clean 判定，阶段耗时来自独立的 stages，勿相加或跨口径相减。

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
- 仅在 8–15 号核解析短条带打点。`dispatch_cores.csv` 的 `prefix_fanout_rows` 是提前处理的源 token 行数，`prefix_fanout_seen_us` 和 `prefix_fanout_issue_us` 对应开始处理和提交完前半段转发的本地观测，不代表硬件到达。该核的 `paired_stripe_arrive_us` 仍为对整条带尾部的观测，可能因处理前半段而晚于实际到达。
- `dispatch_tail.csv` 回传 `prefix_fanout_lanes`、`prefix_fanout_rows`、`prefix_fanout_first_us`、`prefix_fanout_last_us`。BS32 每卡 8 条带、每条带 4 行，提前行数范围 0–16。若整条带已到直接一次处理，提前数应为 0，时间列留空。BS1 和 512 提前数都应为 0。分别汇总提前与未提前的卡次，核对四来源 fold、同目标多专家展开及实际输出行数。
- 每卡每轮选取 `rx_last_output_us` 最晚的接收核，报告该核的 `receive_buffers_ready_us`、`first_packet_ready_us`、`rx_last_ready_us`、轮询与消费累计时间，并分别统计 52–55 核成为最晚核的次数。R52 七项版 BS32 最晚输出均值 41.20 µs，其中轮询累计约 6.95 µs。核对前缀恢复后是否仍有尾部等待。

### Combine

- BS1 核对独立任务核分工、第一笔回传及接收。首次 R53 的本机输入第一次进入最终规约为 8.99 µs，跨机首次提交为 20.86 µs，最后回传观测为 33.64 µs。
- BS32 对比 R53 的首末提交 20.92 和 25.87 µs，R52 同口径为 19.26 和 24.56 µs。标记比较工作量按当前依赖数缩小。核对末次回传、成员等待、双行融合比例及最后输出。
- BS512 的 24 个机内发送核共同分担两类专家行，32 个核负责跨机规约与回传。各核结束第一项工作后独立完成剩余规约。逐卡检查所有发送核的 `member_rows` 之和等于真实有效专家行数。报告最忙发送核、`remote_member_last_submit_us`、`local_member_first_submit_us`、`push_end_us`、最后半区规约和最终输出。R52 参考版的最后一笔回传提交和最后接收观测分别为 169.80、246.80 µs。
- 仍是一条同号卡 WRITE 回传一个 token。首包立即提交。其余包最多暂挂一个，下一任务能推进时先下发独立输入搬运再提交上一包。下一任务没就绪或队列扫描到尾立即提交。无需等其他 token 到齐。通过 `posts_after_prefetch` 统计在下一任务发起读取后提交的次数，不能当成实际重叠时间。每卡次数不超过 `return_wqes - return_qps`。记录 `fused_pairs` 和 `single_inputs`。参与双行规约的占比按 2 × fused_pairs / (2 × fused_pairs + single_inputs) 算，单成员透传除外。双行计算不合并 WQE。

### 参考结果的可比范围

grid-lock H4096、E640 的 BS1、32、512 均衡路由 Combine 均值为 30.069、39.061、204.679 µs，历史路由为 30.056、39.213、223.787 µs。归档采用 16 ms 的门控、100 轮取后 50 轮，未做精度验收。只用于观察差距，R55 按上表目标和原来的 normal 冷测口径执行，不追加其他负载。参考运行记录是 V3，通用包对象与各 BS 的实际静态对象不同。若测试机还保留原 grid-lock 文件，请一并记录各 BS 的 Combine 静态对象 SHA、对应选择的 tiling key 和实际通信模式，缺失时注明。无需重跑参考实验。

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
git fetch origin refs/heads/agent1/ep32-token-wave-r55:refs/remotes/origin/agent1/ep32-token-wave-r55
git switch --detach origin/agent1/ep32-token-wave-r55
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
echo "R55 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r55_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r55_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
