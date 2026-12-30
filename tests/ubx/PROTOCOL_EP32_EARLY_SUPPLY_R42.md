# Round 42 · EP32 小批量首发、单命中直发与跨机持续供数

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

[R40 实测报告](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/8393051/tests/ubx/RESULT_EP32_OVERLAP_ROWS_R40.md) 对应代码 `c07c883`。复用既有数据，不重测基线。括号内为实测减目标，单位 µs。

| BS | Dispatch | Combine |
|---:|---:|---:|
| 1 | 37.0113 (+5.5493) | 49.7583 (+19.4343) |
| 32 | 44.1087 (+7.6917) | 60.2265 (+20.8855) |
| 512 | 172.8433 (−30.8697) | 275.9573 (+51.0583) |

## 本轮改动与判读

**Dispatch 计划和单命中直发**。沿用 R41 计数与四份 fold。仅源 BS ≥ 256、整台对端机器恰好命中一个有效 K 槽时，Dispatch 在原路由元数据中标出这一行。Combine 的索引核或 MTE 发送核将原始 BF16 直接发回源卡，在原 K 槽乘一次 FP32 权重。同一 token 在对端有多个有效 K 槽时仍走机内 2×8 和同号卡回传。每条路径按实际用过的 SQ 回收，检查直发行既不遗漏也不重复。比较 Dispatch clean、Count、前缀、任务构造、最后输出及四份 fold，特别关注小 BS 固定容量下附加位图的代价。

**BS1、32 启动**。保留 2×8 分组和单成员原格式转发。普通 MTE 路径上，跨机规约所需、源 token 编号小于 32 的成员走现有原值行标记，后一行编码时发布上一行通知。源 BS ≤ 32 时跨机路径的多行半区小计和每条 QP 首份多行规约结果也跳过编码。加权顺序、BF16 舍入、队尾 Quiet 不变。本机独立的专家行和本机半区小计仍可压缩。BS64–128 的小计压缩保持开启。检查原值收件、单成员权重、同一轮复用和输出精度。

- 先和 R41 比，再看 R37 两档 clean 的 48.1176、59.3497 µs。R40 的首批回传打点为 28.20、25.15 µs，最后一批 28.20、35.66，接收观测 41.79、54.41，输出完成 43.35、55.34，末次回收 50.49、61.17。每档 160 个卡次均为跨机核收尾。按核对齐机内成员到达、跨半区回传、首笔准备、下发、接收和 Quiet。避免把最后发包到回收整段当成 API 成本。
- normal seed 0 下对端半区只有一个成员的任务分别有 16/31、268/955。对端整机只有一个成员的任务分别为 1/32、19/1023。两者要分开报告。小 BS 本轮不启用跨机单命中旁路。按每次提交等权比较，R37 到 R40 的 BS1 准备开始为 16.86 → 17.98 µs，准备耗时 3.07 → 4.87，提交耗时 5.03 → 4.98。BS32 分别为 22.85 → 23.90、2.15 → 2.65、3.06 → 3.07。与每卡首发单列。若全部按预期走原值，BS1、32 每卡回传载荷比 R40 分别增加 2、63.875 KiB。检查这部分增量是否抵消提前发送的收益。

**BS512 持续供数**。跨机 W2 两个组提前到本机 W0 逐行发送之前。跨机另一半区 W0 的多成员小计、各 QP 首个需要编码的回传走 BF16 原值。已压缩的单成员保留格式。后续只合并已经探测完成的行，先发就绪行，不为凑包追加探测。对照首发、全部活跃 QP 起发、25% / 50% / 75% / 100% 提交、末次接收、输出与回收，检查本地输出有无退化。

1. 每轮全 32 卡按 BS1、32、512 的预期总数如下。普通同号卡回传分别 32、1023、16088 行，跨机单命中旁路 0、0、270 行，`mixed_owners` 30、889、14090，`launch_rows` 0、0、10781。BS32 的 rank 5、QP17 无回传。BS512 每轮直发原值应为 270 × 8192 B，另计 270 × 32 B 通知。核对逐卡字节和每条使用过的 SQ 最终回收。
2. R40 BS512 的 5120 条 QP 时间线中，第 3 至第 4 次提交平均间隔 27.39 µs，其中下批准备前 21.67、准备 4.12、提交 1.60。看 `roce_posts.csv` 的 `wave`、`seq`、`gap_us` 和 `before_prepare_us`，关联 `combine_cores.csv` 的 `gap34_choose_us`、`gap34_relay_us`、`member_submit0_us` 至 `member_submit7_us` 和 `local_w0_scatter_end_us`。提交序号与波次独立，不能把第四批当第四波。统计同卡 80–100、100–120、120–140 µs 的已提交载荷速率，R40 为 19.02、6.81、13.09 GB/s。这是供数速率，实际带宽须从首提交算至末次接收观测。
3. `roce_posts.csv` 与 `roce_supply.csv` 只统计同号卡批次。在 `combine_tail.csv` 单列 `solo_rows`、`solo_payload_bytes`、`solo_sqs`、`solo_first_us`、`solo_last_us`、`solo_quiet_end_us`，再看 `combined_payload_bytes`、`combined_first_us`、`combined_last_us`。直发的发送者与同号卡不同。不用稀疏首包提前替代主路径提前的证据。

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
