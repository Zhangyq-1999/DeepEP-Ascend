# Round 40 · EP32 Dispatch 合并 Count 清理，Combine 提前准备跨机小计并利用输出等待回收队列

本轮只测 [公开仓的 agent1/ep32-overlap-rows-r40](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-overlap-rows-r40)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-overlap-rows-r40-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_OVERLAP_ROWS_R40.md`，归档放在 `tests/ubx/results/ep32-overlap-rows-r40/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是两项均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。表中目标来自参考算子截图，其 gate 和统计轮数有别，本轮保持现有冷测口径。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <224.899 |

[R39 实测报告](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/19d4120/tests/ubx/RESULT_EP32_FUSED_SUBTOTAL_R39.md) 对应代码 `c210e82`。复用既有数据，不重测基线。括号内为实测减目标，单位 µs。

| BS | Dispatch | Combine |
|---:|---:|---:|
| 1 | 37.2885 (+5.8265) | 50.0811 (+19.7571) |
| 32 | 43.6149 (+7.1979) | 60.1598 (+20.8188) |
| 512 | 173.0544 (−30.6586) | 277.4369 (+52.5379) |

## 本轮改动与判读

**Dispatch** 保留 R39 短列表建表。各核读完 Count、发布分片并收齐原有完成标记后，按物理来源分配清理任务。远端连续计数和末尾标记合并清零，机内按帧清理。提前将前缀输入读入已释放的直方图区，与使用另一块 UB 的清理并行。E640、容量 512 时，按原布局推算每卡清理搬运指令平均从 378.5 条减至 45 条，写入字节不变。

- 复查连续回放中空专家、四路 fold、前缀、物理行号、实际权重及是否有上一轮残留。失败时保留首处差异与输入，给出来源、逻辑记录及相邻前缀。
- R39 三档 Count 到齐为 28.19/28.81/40.78 µs，前缀发布到齐 29.28/29.95/41.93，建表完成 32.00/33.18/45.69。结合逐核 `prefix_ready_us`、`tasks_built_us` 与 `count_to_tasks_max_us`（原为 6.48/6.50/8.54）核实节省。继续跟踪 BS512 对比 R32 的 171.073 µs。

**Combine** R39 的融合小计全部命中，BS512 clean 仍比 R38 慢 2.11 µs，BS1 慢 1.50 µs。本轮恢复 R38 的小计舍入，保留短任务快照。将远端另一半区小计作为本半区 K 顺序之后的最后一项，未消费的 K 槽为奇数时配对加载和累加。单专家用原权重，多专家已加权小计权重为 1。最后一行编码完成前发起下一组就绪信息的预读。成员发送核在两个输出窗口连续没有可推进任务时执行一次队尾 Quiet，否则在退出前完成。保持各队列的所有数据、通知和唯一一次回收。

1. 逐卡汇总 `combine_cores.csv` 并对照 `combine_tail.csv`。本轮以本分支的解析器为准，Gather 的专用打点槽含义已变。每轮全 32 卡的跨机双半区行数 `mixed_owners` 应分别为 **30、889、14090**。其中 `paired_halves` 为最后 K 和另一半区合并消费的次数，`resumed_owners` 为从已保存 K 前缀继续的次数，`held_complete` 为本半区 K 已经全部完成的次数。前两项可重叠，最后一项属于恢复行且不计入配对。检查全原值、混合格式、单行和多行的误差。无需追加 BS 或设备端校验。
2. BS1/32 检查首批输入到齐及首发。R39 BS1 首笔实际 RoCE 提交为 27.39 µs，末次 Quiet 为 50.31 µs。以 `roce_posts.csv` 的 `post_us` 判断提交时刻。BS32 的 rank 5、QP17 无跨机任务符合路由。短任务另参考 R37 的 48.1176/59.3497 µs。R40 离线 Combine clean 映像从 608016 降至 560544 B，需结合打点判断冷启动影响。
3. BS512 对照 R39 的成员探测、写回等待和编码等待，每个 Gather 核均值为 48.28、20.47、7.60 µs。预读命中 60.22%，每卡 1570.59 行跨机候选都命中辅助压缩，末个辅助核结束 109.73 µs，跨机所需成员末提交 156.20 µs，半区小计末次发出 233.24 µs。按波对照预读命中、`prepare_us`、`codec_stall_us`、`stage_fence_ticks_us`、`issue_us` 和小计末次发出。不要将编码等待下降直接视为规约变快。
4. BS512 原为 32 条活跃 RoCE QP，每卡 346.94 批、3144320 B 载荷。首发和所有 QP 开始发送为 45.77/80.36 µs，25%、50%、75%、100% 载荷提交为 104.02/166.76/213.22/247.10 µs。末提交已经超过整核目标。单 QP 和全卡最大提交空档分别 60.50/5.55 µs。比较跨机供数是否整体提前，以及首末次实际接收观测。不要将单 QP 空档解释成整卡空转。
5. R39 BS512 末次接收观测 268.25 µs，输出完成 274.13，RoCE Quiet 278.31，成员 URMA Quiet 282.03。160 个卡次中 125 个由成员发送核收尾。检查每卡 7 个成员 SQ 和 16 个半区 SQ 各回收一次。报告 `scatter_early_drains`（Quiet 早于该核输出完成的队列数）、末核角色、Quiet 结束、输出完成以及对应卡次的跨机接收时间。`scatter_tokens_before_quiet` 仅统计回收前已结束全部输出的核，对中途回收的核是保守下界。若提前回收拖慢了输出，按同一核的时间线说明。仅用 clean 判断最终收益。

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
git fetch origin refs/heads/agent1/ep32-overlap-rows-r40:refs/remotes/origin/agent1/ep32-overlap-rows-r40
git switch --detach origin/agent1/ep32-overlap-rows-r40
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
echo "R40 runner exit=$rc"
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r40_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。没有联合通过项时无需 `dc_total.csv`。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r40_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. Combine 在每卡每轮检查 `route_exchanges=0`。记录 `return_qps`、`first_return_us`、`last_return_us`、`last_observed_us`、`last_quiet_us`、`final_last_us`、`output_done_us` 和最后一核。分别对成员、跨半区小计、跨机小计报告压缩与原值行数、实际字节，单列辅助压缩不及的 `late_helper_rows`。逐核核对 1/2/3 行批次加权行数，RoCE 字节应等于小计 payload 加每批 32 B 通知。不要把 Quiet 时间当作远端到达时间。
4. `roce_posts.csv` 的每行是一条 QP 的一次小计提交。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从挑中首行到首条描述符开始，包含规约、编码、寻找可合并行和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括构造、写回可见性等待和提交。逐核 `stage_fence_ticks_us` 同时包含半区提交等待。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
