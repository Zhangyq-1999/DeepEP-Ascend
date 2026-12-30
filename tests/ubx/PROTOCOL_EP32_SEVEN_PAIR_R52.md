# Round 52 · EP32 七项编码与已就绪双行回传

如 R51 已在跑，请先完成并归档，再运行 R52。两版结果分别保存。不补测历史基线。

本轮只测 [公开仓的 agent1/ep32-seven-pair-r52](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-seven-pair-r52)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-seven-pair-r52-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_SEVEN_PAIR_R52.md`，归档放在 `tests/ubx/results/ep32-seven-pair-r52/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。表中目标来自参考算子截图，其 gate 和统计轮数有别，本轮保持现有冷测口径。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <224.899 |


## 本轮要验证的变化

1. Combine 恢复七项无损短码。三个相邻高字节幅值各有正负两个短码，前一个幅值另有一个正短码，其他值走例外。多成员小计和带帧专家行都沿用压缩及原值回退，保留 R51 的帧内轮次，不恢复旧的清空流程。只限制压缩 VF 的补零循环展开，减少地址参数溢出。
2. BS512 只合并同一快照中同时就绪的相邻偶、奇行。QP0–7 的第一笔仍为单行。首行就绪而次行尚未到达时立即发单行，无额外探测。保留 R51 独立的半区与同号卡探测窗口、双输出槽、增量 K 前缀和小 BS 启动逻辑。原值尾行的双行格式和填充在同一个 VF 里写完。
3. 两行都走压缩时，两次 VF 先发起再取长度。仅在复用仍在写出的槽时等待。保留独立 SHMEM 提交函数、同一 QP 单一写核及原有载荷在 DB 前可见的约束。机内 2×8，跨机同号卡与单命中旁路均保留。
4. Dispatch 沿用 R51，H4096 反汇编机器码逐地址核对。BS1/32 目录由不承担量化工作的核 15 直接提交，数据 QP0–7 保持独立。BS512 保留三段传输。仍使用 EP16 SHMEM 补丁，未增加外部通信库和接口。
5. 本地 H4096 clean 反汇编中，R50 的两处编码前 DSB 已消失。汇编仍保留长度依赖、输出槽复用和 SHMEM 后端的 SQ 空间回收及 DB 前等待。以实测判断其是否暴露在关键路径。
6. stages 的逐笔记录用两组编译期常量选字段。移除了旧打点查表在每笔 PostReturn 后生成的 DCCI 和 DSB，16 个字段的顺序和含义不变。跨版本比较以 clean 为准，阶段计数单独看。

## 对比重点

复用 R50 的归档 ed4f049，BS1、32、512 的 Dispatch 为 32.1324、42.4490、172.2034 µs，Combine 为 43.9745、58.8356、263.8713 µs。有 R51 数据时，同列 R51 的三项编码单行版。R46 BS512 Combine 历史为 240.3878 µs。R52 同时改变压缩和聚合，不能把整核差值全部归给单项。

- R50 的 BS512 主路按行 25%、50%、75%、100% 提交时刻为 126.696、176.854、222.215、257.089 µs。每卡平均 281.4 条跨机 WRITE。最后提交 QP 的首次准备前、两次准备间空档、准备和提交分别累计 71.184、112.431、61.075、12.399 µs。使用同一卡次对应 QP 复算这四项。
- 分别报告机内和跨机每行字节、原值回退、`codec_stall_us`、辅助压缩每行耗时和晚到行数，避免把压缩率变化、配对率和额外 WQE 开销混在一起。只按真实采样报告精度和 clean 时延。

1. Dispatch 每卡预期如下。`active_qps` 仅计激活条带，`directory_qps` 单列额外目录 QP，`paired_wqes` 和 `paired_wire_bytes` 含目录、Count 和填充。核对小 BS 目录确实由 15 号核提交。

| BS | 激活 QP | 独立目录 QP | 跨机 WRITE | 每卡字节 |
|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 2 | 5120 |
| 32 | 8 | 1 | 9 | 148992 |
| 512 | 8 | 0 | 48 | 2386176 |

2. Combine 小 BS 报告首份成员、半区小计、首个跨机提交、对端到齐、最终规约结束和短帧探测次数。BS512 逐核对照 `owner_prefetches`、`relay_prefetches`、`prefetch_ready`、`lookahead_windows`、`lookahead_hits`。后两者在新调度中分别表示首个角色未就绪而切换，以及切换后就绪。统计跨机前半区双行连续处理次数 `relay_pair_batches`，与跨机合并 WRITE 分开。按 BS、轮次、rank 异或 8、QP 和波次匹配 `from_relay_pair`。核对每轮 `relay_pair_batches = relay_pairs_merged + relay_pairs_split`。分波列出 W0–7 的双行批次比例。
3. 首末提交、成员及小计、原值回退比例和每卡传输总量均从实际打点回传。按同一发送核相邻记录计算 `本次 post_us - 本次 issue_us - 本次 prepare_us - 上次 post_us`。再跨 QP 合并观察整卡是否有供数空档。不要把负的量化尾差作为真实重叠时长。

### 通信前提与验证范围

- 仅针对当前 HNS 1825 机型。沿用 R43 同一 WRITE 内的有序可见性，要求最后一个 512 B 包对接收端可见时，之前的包及尾标同包的有效数据均已可见。不同 WQE 的 SO 顺序不足以证明该条件。若无法满足，请停测并回报。不能从一条 QP 推断其他 QP 到达。
- 两算子都是 SHMEM 普通 NBI PUT，RoCE 由后端按需回收，机内 URMA 保留队尾回收。打点中的 `auto_roce` 为真，Dispatch 的 `embedded_count` 为真，Combine 的 `embedded_epoch` 为真。两张 tail 表 `explicit_roce_quiets` 必须为 0，RoCE Quiet 时刻留空。Combine 的 `ready_pairs` 为真，`prime_qps=8`。BS1 和 BS32 只发单行，BS512 允许一行或两行，单命中始终单行。
- 自动回收只处理队列空间。这里限定固定 normal 路由、所有 rank 同一调用顺序、同流连续回放、双 bank 和既有跨 rank 输出验收。对给定三档逐行重建了反向依赖。若 A 在第 n 轮写回给 B，则 A 在下一次相同 Combine 结束前需要 B 的下一轮贡献，而 B 必须先消费第 n 轮结果。这覆盖同号卡和 BS512 的 270 个单命中回传。Dispatch 依赖对端的目录、Count 和数据。各测项和 BS 切换保留原有全卡精度验收和正常退出，禁止在未完成时释放通信区。时钟对齐本身不证明 DMA 完成。该实验不覆盖任意单向流量、跨轮路由突变、独立异步流、异常退出或无限回放。出现超时、精度错误或释放异常立即回传。

### 每轮 32 卡合计的路由预期

| BS | 同号卡行数 | 单命中直发行数 | 回传 WQE | 借核行数 | `mixed_owners` | `launch_rows` |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32 | 0 | 32 | 256 | 30 | 0 |
| 32 | 1023 | 0 | 1023 | 0 | 889 | 0 |
| 512 | 16088 | 270 | 16358 减去双行批数 | 0 | 14090 | 10781 |

同号卡回传按实测帧长累计，不能套用旧的原值字节数。活跃 QP 按实际有行的核计，BS1 每卡 1 条，BS32 有 31 张卡各 32 条、另一张 31 条，BS512 每卡 32 条。BS512 单命中合计 2350080 B。核对半区合并和首波行数时分别按角色读取 `half_merged_runs` 和 `launch_rows`。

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
git fetch origin refs/heads/agent1/ep32-seven-pair-r52:refs/remotes/origin/agent1/ep32-seven-pair-r52
git switch --detach origin/agent1/ep32-seven-pair-r52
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
echo "R52 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r52_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r52_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 回传单命中、同号卡、半区小计的行数与实际字节，单列 `late_helper_rows`。核对 `single_posts + 2 × pair_posts = owner_rows`、`return_wqes = single_posts + pair_posts + solo_rows`。`combined_payload_bytes` 包含尾标和填充，不另加 32 B。每行 `roce_posts.csv` 对应一笔同号卡 WRITE，`rows` 应为 1 或 2。核对头八条 QP 的第一笔为单行。只统计实际有回传的 QP。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从选中该批到进入提交段，包含规约、编码、尾标和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
