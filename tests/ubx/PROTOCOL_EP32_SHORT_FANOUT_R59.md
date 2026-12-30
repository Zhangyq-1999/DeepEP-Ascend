# Round 59 · EP32 并行展开短条带，融合短行规约与回传打包

实测父版本为 [R58 7f145ea](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/7f145ea3319319f772f9a3f8b3e08585a1276498)。重点验证 BS1、32 两算子。BS512 只做回归，历史版本无需重测。

本轮只测 [公开仓的 agent1/ep32-short-fanout-r59](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-short-fanout-r59)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-short-fanout-r59-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_SHORT_FANOUT_R59.md`，归档放在 `tests/ubx/results/ep32-short-fanout-r59/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。BS512 Combine 的新目标为严格低于 200 µs，其余五项目标沿用原参考表。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <200.000 |

## R58 基线与要判断的问题

R58 三档联通精度通过。下表是 32 卡各后五轮的 clean 均值。BS512 两项过线，Dispatch 还需追踪 R32 的 171.073 µs。只对照已有记录，不重跑基线。

| BS | R58 Dispatch µs | R58 Combine µs |
|---:|---:|---:|
| 1 |32.2717|33.3303|
| 32 |39.7449|43.1297|
| 512 |172.6491|193.2800|

### Dispatch

R58 的两档小 BS 均无镜像核收尾。BS1 有 159/160 卡次等接收核。BS32 有 109 次等接收、51 次等展开。两档最后接收核的输出分别在 30.87、38.37 µs，镜像核结束在 27.47、34.70 µs。R59 利用镜像核的空余时间分配专家行，同时把短行 scale 和激活一起提前写出。

- BS32 每条跨机条带 4 行。16–23 核各自观测同号卡目录与前两行的末行代际标记，只展开前两行。8–15 核处理后两行，前缀仅读取头和 K 目录，保留整条带一次 fold。两核使用同一份设备端长度，按 token 分工，重复命中同一卡的专家仍只传一次。没有增加跨机 WRITE 或核间交接。BS1 不借核，BS512 保留原有分波。
- 在 dispatch_cores.csv 按 0–7、8–15、16–23、24–27、28–55 分组。报告末核分布、目录到达、Count 转发与收齐、首次探测就绪、末个任务就绪、末次输出、展开与镜像收尾。BS32 每个卡次核对 prefix_fanout_lanes=8、prefix_fanout_rows=16，16–23 核各 2 行，8–15 核为 0。BS1 和 512 无前缀分工。分别报 prefix_fanout_seen_us / prefix_fanout_issue_us 与 8–15 核 paired_stripe_arrive_us / direct_fanout_end_us。核对 8–23 核 FM、Clos、本卡的总行数和字节是否与 R58 等价，避免漏发或重复。重点看镜像核是否重新拖尾。
- 检查三档激活 QP 1/8/8，跨机 WRITE 2/9/48，跨机字节 5120/148992/2386176，local_route_bytes 704/8192/0。核对每档激活与量化 scale 的精度、三元组、四个来源的长度、首行 10 个字、各 K 槽、权重和生产者。

### Combine

R58 BS32 最后提交的 QP 在 160/160 个卡次都依赖另一半区小计。R59 将短行小计的最后一轮 FP32 加权累加、BF16 舍入、移出被尾标覆盖的字和标记写入放进同一 VF。保留 K 顺序、单输入透传、压缩回退、对外字节布局、按 K 前缀增量消费以及 R58 的中转优先。仅在最后一份输入及规约结果均为原值帧时融合。若最后一份输入是压缩帧，沿用原来的解码、打包和写出顺序。BS32 多输入跨机小计仍压缩，BS512 保留 R58 流水。

- 按同一 rank、iteration 找到 roce_posts.csv 里最后提交的 QP，用 combine_cores.csv 的相同核取 short_first_probe_us、short_owner_ready_us、short_half_ready_us。对应的半区生产者在 rank ^ 8，BS32 为 core = qp ^ 16，BS1 为唯一上报 first_relay_frame_us 的空闲核。仅计有半区依赖的样本。R58 BS1/32 生产者发出均值 11.91/15.38 µs，owner 观测半区 14.11/19.61 µs。两卡时间差含核启动偏斜、轮询和其他计算，不能当作网络时延。half_sent0_us 可能被本机来源覆盖。
- 报告 relay_member_post_us、direct_member_post_us、short_polls、short_inputs、原值及压缩包比例、fused_pairs、single_inputs、末次准备与提交，以及各角色收尾分布。按同轮 rank 和 rank ^ 16 对齐跨机最后一次到达观测与输出。下表为 R58 独立打点值，单位 µs。不要用 stages 减 clean 估计等待时间。

| BS | 首发 | 25% 行 | 50% 行 | 75% 行 | 末发 | 配对末收 | 最后输出 |
|---:|---:|---:|---:|---:|---:|---:|---:|
|1|18.94|18.94|18.94|18.94|18.94|32.59|33.89|
|32|19.36|20.61|21.56|22.30|23.33|41.50|42.56|
|512|29.76|67.53|92.95|115.05|141.31|194.17|195.24|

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
git fetch origin refs/heads/agent1/ep32-short-fanout-r59:refs/remotes/origin/agent1/ep32-short-fanout-r59
git switch --detach origin/agent1/ep32-short-fanout-r59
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
echo "R59 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r59_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r59_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
