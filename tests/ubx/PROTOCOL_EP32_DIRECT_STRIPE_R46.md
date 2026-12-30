# Round 46 · EP32 短条带尾标、首波双行回传与分核规约

本轮只测 [公开仓的 agent1/ep32-direct-stripe-r46](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-direct-stripe-r46)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-direct-stripe-r46-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_DIRECT_STRIPE_R46.md`，归档放在 `tests/ubx/results/ep32-direct-stripe-r46/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。表中目标来自参考算子截图，其 gate 和统计轮数有别，本轮保持现有冷测口径。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <224.899 |

## R45 已核验的对照

复用[第五次运行的结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/25fcbd5e6280b228182204604df8785157e72ef8/tests/ubx/RESULT_EP32_READY_PAIRS_R45.md)。实测 8469d6b，run 12300602_ii9rw1cu。时延单位为 µs，括号中为实测减目标。六项中仅 BS512 Dispatch 达标，较 R32 的 171.073 慢 1.08 µs。

| BS | Dispatch | Combine | D+C | Dispatch / Combine 最快最慢卡差 |
|---:|---:|---:|---:|---:|
| 1 | 32.3889 (+0.9269) | 42.1031 (+11.7791) | 74.4920 | 3.58 / 7.32 |
| 32 | 43.1849 (+6.7679) | 54.2832 (+14.9422) | 97.4681 | 2.50 / 4.93 |
| 512 | 172.1504 (−31.5626) | 243.9100 (+19.0110) | 416.0604 | 5.76 / 9.79 |

下列时间来自独立打点，不能直接从 clean 总时间扣减。

- BS1 每卡只回一行。专家行发送、远端半区小计发出、同号卡看到小计、首次跨机提交、源端观测返回、末输出约为 7.76、17.62、21.05、28.86、41.55、43.62 µs。首包准备是优先检查项。BS32 仅有 8 个最终规约核和 8 个本机小计核实际分到任务。
- BS512 相比 R44 提速 8.33 µs。主路 80,440 行用 48,175 笔提交，双行批 32,265 笔。主路首笔 56.76 → 56.73 µs，25% / 50% / 75% / 100% 行数提交由 107.26 / 153.56 / 195.66 / 230.00 变为 105.80 / 147.72 / 188.67 / 219.47 µs。接收末次观测只提前约 6.05 µs，观测至末输出从 3.63 增至 7.11 µs。160 个卡次中 108 个由 40–55 核收尾。
- R45 第 0 波 10,050 行全部单发。排除前八条 QP 的首笔后，按卡、轮、QP、波次找到 3,700 组双单行，最多每卡每轮再少 23.125 笔。两次处理之间常穿插其他任务。前一笔提交到后一笔开始准备的中位间隔为 11.63 µs，不能据此认定第二行早已就绪或值得等待。只在不阻塞首发时尝试拼包。

## R46 代码和判别方法

1. Dispatch 短条带一条连续 WRITE，以末个 512 B 包中两个互补数对携带的轮号取代额外 32 B 通知。路由目录照旧先发，空条带跳过。BS512 保留三阶段流水。BS1 / 32 / 512 每卡依次核对 active_qps 为 1 / 8 / 8，paired_wqes 为 2 / 9 / 48，stripe_ticket_bytes 为 0 / 0 / 256，paired_wire_bytes 为 5120 / 148992 / 2386176。检查末条带可见和专家展开时间，保留四来源 fold 校验。
2. Combine 短任务直接检查本行按 K 顺序需要的标记，跳过整窗口 SIMT 快照。短半区小计按行交错分配，BS32 最终输出从 8 核各 4 行变成 32 核各一行。仅探测自己负责的回传尾标。BS1 保持整行、单 WQE 和免编码。对照上面六个时间点，定位首包前或接收后差距。
3. 跨半区 MTE 回传在两个已有的 UB 标记区间轮换。载荷写回期间填下一份通知，发布前仍等待当前载荷写完。同号卡回传在压缩长度可用前预读下一组局部规约依赖。若无另一组可做，在当前载荷写回时预取下一波。准备地址、完成任务记账后才等待写回并调用公开 SHMEM PUT。没有自行构造 WQE。
4. BS512 的 32 条主路 QP 中，0–7 首笔仍单发，8–31 可从第一笔起合并两行。当前相邻偶奇行属于同一核、同一波，依赖快照未覆盖第二行时只补探一次，不齐立即单发。每批仅一个尾标。两个 12 帧包共 12288 B，两行均为原值时 16896 B。保持两行独立 K 顺序、原有 FP32 累加及 BF16 舍入。统计 wave=0 的双行比例和首笔时间，防止聚合推迟关键首发。对比每行准备和提交成本、供数停顿以及最后到达。若首发更晚而中段相同，先检查补探与首波合并的代价。
5. 长任务每条 lane 的前 32 行仍每次领取 4 行，后半程每次 2 行。40–55 核在首个输出块完成后尝试回收本机小计 SQ。32–39 核仍在中段回收，无合适机会的核保留退出前回收。核对 scatter_early_drains、half_early_drains、last_core、end_after_output_us 和末次接收至输出间隔。每卡 final_rows 应等于 BS，BS1 / 32 的 final_workers 分别为 1 / 32、max_final_tokens 均为 1。BS512 记录实测分布。只有一次组合实验，结合逐阶段数据定位，不能据此将整核收益全部归给某一项。
6. R45 两端均正常退出，解释器回收时出现 ElasticBuffer 析构告警。R46 仅在 runner 完成 destroy 后释放 Python 引用并回收循环引用。回传两端退出日志，包括任何析构异常。

### 通信前提与验证范围

- 仅针对当前 HNS 1825 机型。沿用 R43 同一 WRITE 内的有序可见性，要求最后一个 512 B 包对接收端可见时，之前的包及尾标同包的有效数据均已可见。不同 WQE 的 SO 顺序不足以证明该条件。若无法满足，请停测并回报。不能从一条 QP 推断其他 QP 到达。
- 两算子都是 SHMEM 普通 NBI PUT，RoCE 由后端按需回收，机内 URMA 保留队尾回收。打点中的 `auto_roce` 为真，Dispatch 的 `embedded_count` 为真，Combine 的 `embedded_epoch` 为真。两张 tail 表 `explicit_roce_quiets` 必须为 0，RoCE Quiet 时刻留空。Combine 的 `ready_pairs` 为真。单命中每行一条 WRITE，同号卡每批一条 WRITE，每批一行或两行。
- 自动回收只处理队列空间。这里限定固定 normal 路由、所有 rank 同一调用顺序、同流连续回放、双 bank 和既有跨 rank 输出验收。对给定三档逐行重建了反向依赖。若 A 在第 n 轮写回给 B，则 A 在下一次相同 Combine 结束前需要 B 的下一轮贡献，而 B 必须先消费第 n 轮结果。这覆盖同号卡和 BS512 的 270 个单命中回传。Dispatch 依赖对端的目录、Count 和数据。各测项和 BS 切换保留原有全卡精度验收和正常退出，禁止在未完成时释放通信区。时钟对齐本身不证明 DMA 完成。该实验不覆盖任意单向流量、跨轮路由突变、独立异步流、异常退出或无限回放。出现超时、精度错误或释放异常立即回传。

### 每轮 32 卡合计的路由预期

| BS | 同号卡行数 | 单命中直发行数 | 回传 WQE | 借核行数 | `mixed_owners` | `launch_rows` |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32 | 0 | 32 | 256 | 30 | 0 |
| 32 | 1023 | 0 | 1023 | 0 | 889 | 0 |
| 512 | 16088 | 270 | 16358 减去双行批数 | 0 | 14090 | 10781 |

BS1 / 32 同号卡传输合计 278528 / 8904192 B。活跃 QP 按实际有行的核计，BS1 每卡 1 条，BS32 有 31 张卡各 32 条、另一张 31 条，BS512 每卡 32 条。BS512 单命中合计 2350080 B。核对半区合并和首波行数时分别按角色读取 `half_merged_runs` 和 `launch_rows`。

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
git fetch origin refs/heads/agent1/ep32-direct-stripe-r46:refs/remotes/origin/agent1/ep32-direct-stripe-r46
git switch --detach origin/agent1/ep32-direct-stripe-r46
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
echo "R46 runner exit=$rc"
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。R40 的附加环境说明手填成 160 和 5，与实际配置不符。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，按最终提交内容复核 SHA256SUMS。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r46_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r46_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. Combine 在每卡每轮检查 `route_exchanges=0`。记录 `return_qps`、`first_return_us`、`last_return_us`、`last_observed_us`、`final_last_us`、`output_done_us` 和最后一核。分别对成员、跨半区小计、跨机小计报告压缩与原值行数、实际字节，单列辅助压缩不及的 `late_helper_rows`。核对 `return_runs_3=0`、`single_posts + 2 × pair_posts = owner_rows`、`return_wqes = single_posts + pair_posts + solo_rows`。BS1 和 BS32 的双行批数为 0。BS512 按卡逐轮报告双行比例、首批格式、WQE 总数和原值回退，不限定双行批数。`combined_payload_bytes` 包含尾标和填充，不再加 32 B。不要把本地提交时间当作远端到达时间。
4. `roce_posts.csv` 的每行是一条 QP 的一次小计提交，按 rows 区分单行和双行。比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从选中该批到写回完成等待开始，包含规约、编码、尾标和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括写回可见性等待及 SHMEM 构造和提交。逐核 `stage_fence_ticks_us` 同时包含半区提交等待。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
