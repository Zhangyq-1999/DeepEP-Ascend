# Round 43 · EP32 双算子免轮尾 RoCE Quiet、单 WQE 回传与小 BS 借核

本轮只测 [公开仓的 agent1/ep32-embedded-epoch-r43](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-embedded-epoch-r43)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-embedded-epoch-r43-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_EMBEDDED_EPOCH_R43.md`，归档放在 `tests/ubx/results/ep32-embedded-epoch-r43/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是两项均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。表中目标来自参考算子截图，其 gate 和统计轮数有别，本轮保持现有冷测口径。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <224.899 |

[R41 实测报告](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/c5160ef/tests/ubx/RESULT_EP32_FIRST_WAVE_R41.md) 对应代码 `214c3ed`。复用历史数据，不追加基线测试。括号内为实测减目标，单位 µs。

| BS | Dispatch | Combine |
|---:|---:|---:|
| 1 | 34.5449 (+3.0829) | 50.9033 (+20.5793) |
| 32 | 43.4798 (+7.0628) | 61.5085 (+22.1675) |
| 512 | 172.3410 (−31.3720) | 245.2548 (+20.3558) |

## 本轮改动与判读

本轮建立在 [R42 的 cae01ff](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/cae01ff1d09c18f42b938327918daf1007d4851b) 上。**请在两机重新 fetch 本分支最新 HEAD，重建 wheel 与 JIT。此前的 8af98b6 保留 RoCE Quiet，已有结果按原 SHA 单独归档，无需补跑。** 两机先核对完整 SHA 一致。本轮只跑最新版本。若 R42 或首版 R43 已有相同口径实测就直接引用。多项变动共同测量，不对单项收益作因果归因。

### Dispatch 和 Combine 均取消逐轮 RoCE Quiet

- 在本协议的 EP32 56 核、双机、容量 512、配对 Count 与真实四份 fold 路径，Dispatch 同号卡、Combine 同号卡与单命中直发均通过 SHMEM 公开普通非阻塞 PUT 下发。每条物理 SQ 单核持有，HNS 1825 在 SQ 或 CQ 余量接近阈值时自行回收。未将等待挪到计时区外。机内 URMA 同步与回收保留。
- Dispatch 旧的批量 defer/submit 需要保留批次工作区至 Quiet 返回，因此路由和小条带改为同队列普通有序 PUT，先数据后对应通知。跨机数据 WQE 数不因此增加，分别敲 DB 可能增加提交耗时和 CQE。大 BS 的三阶段发送仍用帧内轮次，Count 的独立发送现在也计入 `rdma_wqes`。
- 两份打点 JSON 都应标记 `auto_roce=true`。在两张 tail 表分别回传 `active_qps`、`explicit_roce_quiets`，后者应为 0。RoCE 的 Quiet 时刻留空，不填 0 或用 kernel 结束时刻替代。按提交计数核对活跃 QP。Dispatch 三档每卡预期 1、8、8 条，`paired_wqes` 分别为 4、18、48。Combine 同号卡预期 1、16、32 条，单命中直发另列。内部按需回收会落在 PUT 耗时内，记录逐轮间隙、末笔、接收观测、输出、整核和离群 rank。若本次深度不足以触发回绕，标为未覆盖，不追加测试点。
- 自动回收只处理队列空间。这里限定固定 normal 路由、所有 rank 同一调用顺序、同流连续回放、双 bank 和既有跨 rank 输出验收。对给定三档逐行重建了反向依赖。若 A 在第 n 轮写回给 B，则 A 在下一次相同 Combine 结束前需要 B 的下一轮贡献，而 B 必须先消费第 n 轮结果。这覆盖同号卡和 BS512 的 270 个单命中回传。Dispatch 依赖对端的目录、Count 和数据。各测项和 BS 切换保留原有全卡精度验收和正常退出，禁止在未完成时释放通信区。时钟对齐本身不证明 DMA 完成。该实验不覆盖任意单向流量、跨轮路由突变、独立异步流、异常退出或无限回放。出现超时、精度错误或释放异常立即回传。

### 一条 WRITE 携带回传数据和完成信息

- 同号卡小计、单行透传、单命中直发均按 token 用 SHMEM 公开接口发一次 RoCE WRITE。删除独立的 32 B ready 写入及收发槽。每条 SQ 仍由单核提交。R42 原本就把数据与通知放在一次提交中，预计减半的是回传 WQE 数，不能推断 DB 或 CQE 同比例下降。
- 仅在目标 HNS 1825 上验证。依赖同一次 WRITE 中各 512 B 包按序对接收端可见，末包中的两个 32 位字一起可见。不同 WQE 之间的 SO 语义本身不能推出这个条件。不跨 token 或 QP 推断数据已经到达。若平台不满足该条件，停止此实验并回报。
- 固定槽距 8704 B，数据右对齐。接收核每次按固定步距取末尾 32 B，用末两字的 epoch 和 epoch XOR 压缩帧数解出到达状态及格式。压缩编码至少预留 8 B，不够时增加一帧或原值回退。原值格式两字均为 epoch，H4096 用 8192 B BF16 加一帧。规约时只取有效数据，FP32 加权和累加顺序不变。机内成员与半区小计原有通知仍保留。
- 相对 R42 每条原值行净增 480 B。压缩行帧数不变时节省 32 B。分别回传封包和 GM 等待、下发、接收观测、最后输出与整核时间。检查新增的原值字节和跨步读取是否抵消下发收益。每次回放验证输出，出现差异优先保留首次失败轮次、rank、token、对应原值或压缩格式及前后两轮信息，检查旧轮次误判、原值回退和尾字覆盖。

### 小 BS 机内发送借核

56 个 AIV 且有 Dispatch 生成的计划时，四个相关源的有效长度均不超过 32 才启用。每核根据同一份设备端长度算出分工，不引入队列、核间握手或全核同步。借核只走机内 MTE。极端倾斜进入 URMA 时仍由原核独占 SQ。

| BS | 机内及跨机规约 | 机内专家行 | 重点检查 |
|---:|---|---|---|
| 1 | 核 0 负责同号卡，核 8 处理另一半区 | 可借 22 核，均衡路由下实际 8 核各 1 行 | 每卡仅一条活跃回传 SQ。核对成员到达、首发和输出能否提前 |
| 32 | 核 0–15 负责 Gather，每核每种角色最多 2 个 token，核 24–31 直接进入最终规约 | 核 16–23 与 32–55 共 32 个发送核，每核 8 行 | 核对提前参与发送的 64 行和 16 条活跃同号卡 SQ，关注首笔和末笔是否一起提前 |
| 512 | 保留 32 个 Gather 核和原有跨机优先顺序 | 保留 24 个原发送核和原有辅助压缩 | 按同号卡和单命中旁路分别核对字节、WQE、压缩命中和供数间隙 |

按卡次回传 `gather_cores`、`borrowed_senders`、`borrowed_rows`、`borrowed_end_us`、`first_final_worker_us`、`return_qps`。Gather 角色数包含只做半区规约的核。小 BS 的机内 MTE 行数包含本地行引用。BS1 原先也有 8 个核各做 1 行，借核不增加有效并行度。BS32 从每核 10–11 行降到 8 行，但同号卡单核任务增多，需核对第二次提交与尾部等待。两档保留 R42 的原值策略。

R41 对每卡每轮最后一个完成 Quiet 的同号卡核，按同一核取时刻的均值如下。R43 改按每卡最晚提交的同号卡核分析，BS32 分开看两笔提交。两个版本选择尾核的依据不同。两档 R41 均有 160/160 卡次 Quiet 晚于本卡末次输出。两者分属出向回收与入向计算，差值不能直接视为可节省的时间。单位为 µs。

| BS | 路由就绪 | 尾核开始准备 | 尾核提交 | 本卡末次输出 | 最晚 Quiet |
|---:|---:|---:|---:|---:|---:|
| 1 | 3.31 | 18.24 | 28.16 | 43.63 | 51.07 |
| 32 | 3.14 | 30.12 | 35.26 | 56.62 | 61.30 |

### 每轮 32 卡合计的路由预期

| BS | 同号卡行数 | 单命中直发行数 | 回传 WQE | 借核行数 | `mixed_owners` | `launch_rows` |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32 | 0 | 32 | 256 | 30 | 0 |
| 32 | 1023 | 0 | 1023 | 2048 | 889 | 0 |
| 512 | 16088 | 270 | 16358 | 0 | 14090 | 10781 |

以上只用于离线核对，取固定 normal seed 0。BS1、BS32 回传字节分别为 278528、8904192 B。BS32 只有 1023 条同号卡行，但每卡仍有 16 个活跃同号卡 QP。BS512 直发 2350080 B。同号卡按逐笔实际字节汇总。结合 `late_helper_rows`、`return_input_prefetches` 及 `roce_supply.csv`，对比首笔、全部 QP 首发、25% / 50% / 75% / 100% 载荷提交、末次接收与输出完成。R41 BS512 上述时间依次为 53.36、78.48、103.70、146.06、186.40、216.00、241.13、247.28 µs。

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
git fetch origin refs/heads/agent1/ep32-embedded-epoch-r43:refs/remotes/origin/agent1/ep32-embedded-epoch-r43
git switch --detach origin/agent1/ep32-embedded-epoch-r43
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
echo "R43 runner exit=$rc"
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。R40 的附加环境说明手填成 160 和 5，与实际配置不符。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。按最终提交的文件内容复核哈希。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r43_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。没有联合通过项时无需 `dc_total.csv`。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r43_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. Combine 在每卡每轮检查 `route_exchanges=0`。记录 `return_qps`、`first_return_us`、`last_return_us`、`last_observed_us`、`final_last_us`、`output_done_us` 和最后一核。分别对成员、跨半区小计、跨机小计报告压缩与原值行数、实际字节，单列辅助压缩不及的 `late_helper_rows`。同号卡每笔 1 行，核对 `return_runs_2`、`return_runs_3` 均为零，`return_wqes = owner_rows + solo_rows`。`combined_payload_bytes` 包含尾标和填充，不再加 32 B。不要把本地提交时间当作远端到达时间。
4. `roce_posts.csv` 的每行是一条 QP 的一次小计提交。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从选中该行到写回完成等待开始，包含规约、编码、尾标和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括写回可见性等待及 SHMEM 构造和提交。逐核 `stage_fence_ticks_us` 同时包含半区提交等待。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
