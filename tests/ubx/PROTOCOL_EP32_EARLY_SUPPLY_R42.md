# Round 42 · EP32 小批量首发、单命中直发与跨机持续供数

**本次更新只补采集失败时的诊断，不要求重跑 R42。** 机器空闲后优先执行已发布的 [R43](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/8954681c3021121ac8c3d24de536976a735f620c/tests/ubx/PROTOCOL_EP32_EMBEDDED_EPOCH_R43.md)。保留 R42 原始运行的实测提交号 `cae01ff`。该轮 BS1 Dispatch 预检通过，clean 回放缺失全部 10 对等待和算子记录，没有可计入的时延。两机均有其他任务同时占卡，具体原因待核实。

如后续使用本分支遇到采集不全，请保留各 rank 的 `replay_00_failure.json`、`kernel_details.csv`、`op_summary_*.csv` 和 profiler 日志，标明当时双机是否有其他作业。失败文件保存设备时钟记录及输出校验状态，可区分回放未写入、时钟迟到和采集缺项。任一 rank 缺样本，整组时延无效。

本轮只测 [公开仓的 agent1/ep32-early-supply-r42](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-early-supply-r42)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-early-supply-r42-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_EARLY_SUPPLY_R42.md`，归档放在 `tests/ubx/results/ep32-early-supply-r42/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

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

**先看回传是否提前，再看整核能否变快。** R41 的 BS512 机内成员末提交从 156.93 提前到 122.88 µs，半区小计从 231.81 提前到 200.78 µs。跨机首发却从 47.23 推迟至 53.36 µs。R42 保留 R41 成员波次顺序和原有 Count 优化，仅测一版综合方案。若有收益，不将整轮差值归于单一改动。

### 每个跨机 token 独立提交

- 同号卡每条 SQ 由本核独占。每个就绪 token 单独提交一条数据 WQE 和一条有序 ready WQE，共用一次 DB。使用 SHMEM 公开 defer/submit。无逐行 Quiet，队尾回收。收到一行就可以用，收件位置由固定 token 槽计算。保留机内半区小计合并和 URMA 批量下发。
- 在当前行编码、GM 写回和 WQE 构造期间，只预读同窗口中已确认就绪的下一行首个 K 槽。首包不做此预读。没有可用下一行就直接提交，不额外轮询相邻行。按核和全卡回传 `return_input_prefetches`、`stage_fence_ticks_us`、`codec_stall_us`、`prepare_us`、`issue_us`。`return_input_prefetches` 记录发起次数，不能直接解释为节约时间。
- 保留现有 2×8 分组。源 BS ≥ 256 且整个对端节点只命中一个有效 K 槽时，Dispatch 利用现有路由在 handle 内标出对应专家行。索引核或 MTE 发送核把原值直接发回源卡，在原 K 槽乘一次 FP32 权重。排除该行的机内转发及同号卡重复发送。其他跨机任务继续用同号卡。首轮各 QP 的第一份待编码结果及跨机路径 W0 多成员半区小计使用原值，已压缩的单行转发保留格式。检查增量元数据对 Dispatch 的影响。

### BS1 和 BS32

整个短批量 Combine 走 BF16 原值。普通 MTE 的前 32 个 token 走原值行标记，源 BS ≤ 32 时两种半区小计、跨机回传都不编码。BS64–128 保留小计压缩。单成员转发不改变精度，原 FP32 权重只用一次。核对 `packed_members`、`half_packed`、`packed_returns` 对应的实际编码行数为零。不要把聚合计数或复用的打点字当作编码行数。

| R41 指标，单位 µs | BS1 | BS32 |
|---|---:|---:|
| 每卡首个 post | 28.16 | 24.99 |
| 逐请求准备开始均值 | 18.24 | 23.95 |
| 逐请求准备耗时均值 | 4.91 | 2.56 |
| 逐请求提交耗时均值 | 5.01 | 3.19 |
| 最后接收观测 | 42.06 | 55.59 |
| 最后输出完成 | 43.63 | 56.62 |
| 最后 RoCE Quiet 完成 | 51.07 | 61.30 |

小 BS 原来每个活跃 QP 就只有一次提交，主要测去压缩的效果。两档每卡回传载荷预期增加 2 和 63.875 KiB。检查首发提前是否抵消末次到齐和 Quiet 的变化。与 R37 两档 clean 的 48.1176、59.3497 µs 也作对照。对端另一半区单成员为 16/31、268/955，整机单成员为 1/32、19/1023。小批量不启用跨机单命中旁路。

### BS512

1. R41 每卡平均 300.26 批同号卡提交，含 210.93 批双行。R42 预期同号卡 502.75 批，单命中直发 8.44 批。逐核检查每笔 `rows=1`，`return_runs_2`、`return_runs_3` 为零，16 笔以内，每笔数据和 ready 随同一次 DB 提交。上限指 32 个同号卡 SQ 各自每轮的提交次数。直发 SQ 单独统计。
2. R41 跨机全部 QP 起发 78.48 µs，25% / 50% / 75% / 100% 载荷提交为 103.70 / 146.06 / 186.40 / 216.00 µs。末次接收观测、输出和 RoCE Quiet 完成为 241.13 / 247.28 / 250.51 µs。重点判断逐行发送能否缩短主链路尾部，还是更多 DB 导致下发变慢。按实际载荷和行数归一化比较，保留单 QP 与全卡统计。
3. 对照 `roce_posts.csv` 的 `wave`、`seq`、`gap_us`、`before_prepare_us` 和 `combine_cores.csv` 的 `gap34_choose_us`、`gap34_relay_us`、`member_submit0_us` 至 `member_submit7_us`、`local_w0_scatter_end_us`。第几批和第几波分开统计。单行提交改变了每批行数，应按真实波号、载荷分位和固定时间窗定位中段减速。R41 在 80–100、100–120、120–140 µs 的每卡提交速率为 19.22、19.41、17.77 GB/s，R40 中间一档只有 6.81 GB/s。
4. `roce_posts.csv` 与 `roce_supply.csv` 只统计同号卡。在 `combine_tail.csv` 单列 `solo_rows`、`solo_payload_bytes`、`solo_sqs`、`solo_first_us`、`solo_last_us`、`solo_quiet_end_us`，再看 `combined_payload_bytes`、`combined_first_us`、`combined_last_us`。直发的发送者与同号卡不同。单命中首发提前不代表同号卡首发提前。跨机带宽按实际匹配的发送端首笔提交到接收端末次观测估算，提交速率不能当作带宽。

### 每轮 32 卡合计的路由预期

| BS | 同号卡行数 | 单命中直发行数 | `mixed_owners` | `launch_rows` |
|---:|---:|---:|---:|---:|
| 1 | 32 | 0 | 30 | 0 |
| 32 | 1023 | 0 | 889 | 0 |
| 512 | 16088 | 270 | 14090 | 10781 |

BS32 的 rank 5、QP17 无跨机行。BS512 每轮直发载荷为 270 × 8192 B，另计 270 × 32 B 通知。核对四份 fold、单命中位图、实际字节、原值回退、空任务和所有用过的 SQ 都正常回收。检查 Dispatch 对比 R41 的 Count 到齐 25.28、25.05、35.15 µs 和任务构建 28.89、29.45、40.02 µs。所有预期值只用于离线核对。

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
git fetch origin refs/heads/agent1/ep32-early-supply-r42:refs/remotes/origin/agent1/ep32-early-supply-r42
git switch --detach origin/agent1/ep32-early-supply-r42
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
echo "R42 runner exit=$rc"
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。R40 的附加环境说明手填成 160 和 5，与实际配置不符。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。按最终提交的文件内容复核哈希。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r42_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。没有联合通过项时无需 `dc_total.csv`。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r42_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. Combine 在每卡每轮检查 `route_exchanges=0`。记录 `return_qps`、`first_return_us`、`last_return_us`、`last_observed_us`、`last_quiet_us`、`final_last_us`、`output_done_us` 和最后一核。分别对成员、跨半区小计、跨机小计报告压缩与原值行数、实际字节，单列辅助压缩不及的 `late_helper_rows`。逐核核对 1/2/3 行批次加权行数，分别核对同号卡和单命中直发，RoCE 字节等于两路载荷加每批各 32 B 通知。不要把 Quiet 时间当作远端到达时间。
4. `roce_posts.csv` 的每行是一条 QP 的一次小计提交。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从挑中首行到首条描述符开始，包含规约、编码、寻找可合并行和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括构造、写回可见性等待和提交。逐核 `stage_fence_ticks_us` 同时包含半区提交等待。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
