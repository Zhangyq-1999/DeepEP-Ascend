# Round 52 · EP32 Combine 独立参考版

**本次请测独立参考版。** 请确认两机都在下表第一行的分支，使用最新相同 SHA。若已启动 e2aad9d，完成原任务后按实际 SHA 单独回传。已跑的七项版结果正常归档，两个版本不得混算。两版分别使用独立 checkout、wheel、JIT 缓存和结果目录。

| 用途 | 代码分支 | 结果分支 | Combine 识别方式 |
|---|---|---|---|
| 本次独立对照 | `agent1/ep32-pair-reference-r52` | `agent1/ep32-pair-reference-r52-results` | 三项字典、统一待办队列、同号卡逐 token 发送 |
| 已测七项版 | `agent1/ep32-seven-pair-r52` @ `6a1d568` | `agent1/ep32-seven-pair-r52-results` | 七项短码、分开探测、相邻两行可合并 |

本轮只测 [公开仓的 agent1/ep32-pair-reference-r52](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-pair-reference-r52)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或续写结果分支 `agent1/ep32-pair-reference-r52-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_PAIR_REFERENCE_R52.md`，归档放在 `tests/ubx/results/ep32-pair-reference-r52/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。表中目标来自参考算子截图，其 gate 和统计轮数有别，本轮保持现有冷测口径。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <224.899 |


## 参考版做了什么

独立对照 [七项版 6a1d568](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/6a1d568919de4867faa0bbbc4c8324b6d1c9e1a1)。Dispatch 及其 SHMEM 补丁不动，两版的 H4096 Dispatch clean 设备指令相同。变化集中在 Combine。用 [f9d61e0 源码](https://github.com/Zhangyq-1999/DeepEP/blob/f9d61e0/reference/a5_roce/moe_distribute_combine_v2_a5_roce.h) 和 [d726b20 归档](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/d726b202d0553acf3388563209bea7487eb34e41/reference/ep32-grid-bs512) 中 BF16 模板 140 核对流水。该模板与跑分记录中的静态对象哈希不同，不能将其 PC 当作实测路径。

1. 对于此次 56 核、H4096 的真实 Dispatch 计划，两个远端来源的最大有效长度决定同号卡规约核数，上限 32。每个规约核独占自己的 QP，交替放入跨半区和跨机任务。其余核先发送专家行，再计算本机半区小计。全部核按 token 分工完成最终规约。
2. 机内 2×8，用 MTE 直写带轮次的 512 B 帧，FM 和 Clos 均不走机内 RDMA。第一个帧尾记录轮次及帧数，其余有效帧独立匹配轮次。每帧只抓 8 B 标记，双缓冲探测，先预取下一个任务，再处理当前任务。只消费已到达的连续有效 K 前缀，保持 FP32 累加顺序。
3. 三项高字节字典、原值回退、帧标记在同一 VF 内。多成员加权归约后转换 BF16，再无损编码。半区只剩一项时直接转发完整带标记数据。跨机也仅一份输入时继续转发，未加权的单专家由最终接收者乘一次对应权重。半区合并值不重复加权。按 UB 容量保留中间和或用两个槽交替暂存，空间不足的半区任务等该 token 自身就绪。
4. 每个有远端贡献的 token 从同号卡提交一次 RoCE WRITE，源和收件槽均独立。取消跨机单命中旁路、双行凑包和独立 ready。允许先发起 GM 写回，再构造 WQE。保留 SQ 按需回收以及 DB 前的可见性等待。
5. 本版沿用 DeepEP 的 fold、FP32 权重及最终输出语义。使用 AscendC 和 SHMEM 公开调用，不引入 Hcomm。参考实现的描述符和 CQE 策略、权重布局、分核依据、最终舍入位置与此实现有差异。其他形状中未满足帧路径条件的仍用兼容路径，不能据本轮推断其性能。

## 本地反汇编对照

CANN 9.2.T101，dav-3510，H4096，关闭浮点收缩。下表地址对应本地链接基址 0 的 Combine clean 和参考归档模板 140。带行号重编和 clean 的 160739 条反汇编记录逐地址及机器码相同。打点版另编，地址不同。只对比依赖与静态指令，不按指令数换算时延。

| 多成员跨机路径 | 归档模板 | 本版 |
|---|---|---|
| 编码 VF 发起 | 0x11a64 | 0x25f8 |
| 取长度前等待、读取 | 0x11a78、0x11a8c | 0x2638、0x2640 |
| 载荷写回 GM | 0x122d0 | 0x28b8 |
| 描述符构造 | 0x123e0–0x124f4 | 0x28fc 进入公开 SHMEM，0x3438 起 可见字段存储 |
| 写 SQ | 0x12a74 | 0x3688 |
| 敲 DB | 0x12b1c | 0x37dc |

两版在 GM 写回和构造 WQE 之间都没有立即等待 MTE3。参考端在构造后等待载荷，本版在 0x2b64 通过 MTE3 流水排序，后端仍有 SQ 空间不足时的回收分支，以及写 SQ 后 0x36bc、敲 DB 前 0x37d4 的等待。保留公开 SHMEM 的提交语义。实测时把这段后端代价计入 issue。

H4096 带帧编码 VF 按入口至 SEND 统计，e2aad9d 为 122 条，本版为 121 条，归档模板 140 为 120 条。原来每行预先写零 12 × 256 B，之后再覆盖字典和例外区域。本版从最后一个有效偏移读取例外数，沿当前例外字节流末尾追加两个 256 B 的零向量，防止末帧带出旧槽内容。保留原值回退的写后写屏障。VLOOP 从 3 处降到 2 处，SMEM_BAR.VST_VST 从 2 处降到 1 处，SPRSTI 从 2 处降到 1 处。多出的两组 VSQZ 和 VSTUR 在循环外执行，不改变帧数和传输字节。兼容布局保留原有填充。H4096 clean 无 DSB，stages 的收尾仍有两处。H3840 clean 和 H4064 stages 也已离线编译。指令数不代表实测时延。

## 核实参考路径

[实测归档](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/de9aef38f8fe89ee8cc5d0d88e40954dc7223506/reference/ep32-grid-bs512/profiling/h4096_e640_bs512/balanced/workload_config.json#L247-L256) 中 H4096 三档 balanced 和 trace 均记录 pair、ub_mem、56 AIV、QP 容量 32、计划标记 0x50413810。按[归档源码](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/de9aef38f8fe89ee8cc5d0d88e40954dc7223506/reference/ep32-grid-bs512/operator_impl/moe_distribute_combine_v2/op_kernel/arch35/moe_distribute_combine_v2_a5_roce.h#L3267-L3292)，机内先合并同一 token 的多份贡献，Gather 自己提交该 token 的跨机 WRITE。最多 16 个 token 的分组属于另一条独立发送核路径。参考路径只有最后一笔请求 CQE，本版公开 SHMEM PUT 每笔都请求 CQE。参考可以在刷出上一包之前发起下一任务的读取，本版在当前任务内提交。两边的启动、队列维护成本和就绪检测仍需靠打点区分。

按 R51 配置重建的 normal seed 0 全局 TopK ID，以 rank、token、K 顺序按小端 int32 序列化，三档 SHA-256 都匹配参考 balanced 的 ids_sha256。激活生成、权重、门控、统计轮数仍有差异。不要把 trace 当作同路由对照。

## 核对与诊断

对照已回传的 R51 clean。按 BS 1、32、512，Dispatch 分别为 32.6823、43.3411、172.6572 µs，Combine 分别为 45.5865、58.3370、257.3112 µs。R51 的 BS512 主路打点首笔和末笔提交为 58.394、248.476 µs。R50 的 257.089 µs 也是主路末笔提交，不能当成末次到达。R50 的 BS1 逐笔记录平均在 19.02 µs 开始准备，在 26.94 µs 完成首笔提交。优先检查准备前等待、单成员转发、帧数和提交开销。BS512 检查跨机供数空档与 GM 暂存次数。参考版同时改变了多处流水，不能把差值归因于单个改动。

下表按同一份 normal seed 0 路由重建，每轮合计 32 卡。FM、Clos 专家行不含本卡回写及半区小计。半区小计另加到 Clos 流量。跨机列只计数据 WRITE。实测出现分歧时保留逐卡记录并标出首个差异。

| BS | 规约核 / 发送核（每卡） | 本卡行 | FM 行 | Clos 行 | 半区小计 | 其中单成员 | 混合两半区 | 跨机 WRITE |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 / 55 | 39 | 85 | 132 | 63 | 30 | 30 | 32 |
| 32 | 32 / 24 | 1070 | 3076 | 4046 | 1911 | 536 | 889 | 1023 |
| 512 | 32 / 24 | 16270 | 49310 | 65492 | 30483 | 8593 | 14090 | 16358 |

- Combine 的 layout 应包含 `wire_reference`、`single_returns`、`embedded_epoch`、`auto_roce`。BS1 每卡有一个活跃 QP。BS32 有一张卡 31 个，其余 32 个。BS512 每卡 32 个。逐波按实际 token 号归类，仅看发出请求的 QP。
- 报告 `member_rows`、`partial_tokens`、`half_single`、`mixed_owners`、`incremental_steps`、`partial_spills` 和 `first_local_fold_us`。半区的下发时间看 `half_sent*_us`，接收观察看 `half_seen*_us`。观察时刻包含轮询和 K 前缀等待，不能当作物理到达时刻。不要把本版未采集的历史辅助核字段当作实际测量。
- Dispatch 保持 R51。按 BS 顺序，激活 QP 数为 1、8、8，额外目录 QP 数为 1、1、0。每卡跨机 WRITE 为 2、9、48，每卡字节为 5120、148992、2386176。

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
git fetch origin refs/heads/agent1/ep32-pair-reference-r52:refs/remotes/origin/agent1/ep32-pair-reference-r52
git switch --detach origin/agent1/ep32-pair-reference-r52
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
echo "R52 reference runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。CSV 建议直接 gzip 或在计算 SHA256 前统一成 LF，避免 Git 提交时换行符变化。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r52ref_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r52ref_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，包含本次消费、必要的编码和发起写回。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
