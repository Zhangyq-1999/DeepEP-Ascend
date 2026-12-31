# Round 63 · EP32 接收标记归并与配对规约专用入口

**修正后复测**。首测 `ed65151aa2566ddb77bbc3de646fbbc0e9e37570` 的两机可用 UB 均为 221184 B。原入口要求 262144 B，首测 Combine 实际走了通用入口。修正仅涉及 Combine 静态 JIT 选择，Dispatch、设备算法、数据及计时口径保持一致。拉取该分支最新提交并重建 wheel，只跑 BS1、32、512。请在原结果分支按新 SHA 追加，保留首测目录和报告。用下表作为同轮对照，并在两机分别核对生成的 JIT 源。

| BS | 首测 Dispatch µs | 首测通用 Combine µs |
|---:|---:|---:|
| 1 | 32.1835 | 34.1220 |
| 32 | 39.4626 | 43.4594 |
| 512 | 172.2052 | 194.3892 |

R63 初版父提交为 [R62 880d856](https://github.com/Zhangyq-1999/DeepEP-Ascend/commit/880d8560c91b1b1f3b020fe9b0d223944f2fdc52)。优先验收 BS1、32，BS512 回归。仅测公开仓 [agent1/ep32-folded-entry-r63](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-folded-entry-r63)。默认一次初始化只跑 1、32、512 三档的 clean 和 stages。另备 Dispatch 分界扫描。两机只能选择同一种启动命令，不重复测三档。不更新正式 PR。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。联合验收使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。仅当 Dispatch 精度失败时允许下文的独立 Combine 诊断。
- 在公开仓新建或追加结果分支 `agent1/ep32-folded-entry-r63-results`，保留原始记录，不要强推。报告放在 `tests/ubx/RESULT_EP32_FOLDED_ENTRY_R63.md`，归档放在 `tests/ubx/results/ep32-folded-entry-r63/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## 验收目标

同一版本、真实串联且精度通过的 clean 全卡均值必须逐项严格低于目标。每项报告实测、实测减目标和最快最慢卡差，单位 µs。六项都通过才算达标。D+C 是同档两项真实串联且精度均通过时的 clean 均值之和，不含专家运算，不能用合计抵消单项退化。独立构造的 Combine 和打点耗时不参与达标判定。BS512 Combine 的新目标为严格低于 200 µs，其余五项目标沿用原参考表。使用未舍入的均值判定。首次结果仅作对照，不与本次测量拼接。

| BS | Dispatch 目标 | Combine 目标 |
|---:|---:|---:|
| 1 | <31.462 | <30.324 |
| 32 | <36.417 | <39.341 |
| 512 | <203.713 | <200.000 |

## 对照和诊断

报告实测减 R62 的变化。R61 为接收列表对照，正式 PR #117 的 621167b 是独立 clean 对照，运行环境及构建形态不同，不能归因于单一修改。BS512 Dispatch 另对照 R32 的 171.073 µs。

| BS | R61 D/C | R62 D/C | PR #117 D/C |
|---:|---:|---:|---:|
| 1 | 32.1859 / 34.1298 | 32.1099 / 33.9495 | 32.3335 / 30.6775 |
| 32 | 39.6805 / 44.1775 | 40.5015 / 43.6099 | 41.5203 / 39.3598 |
| 512 | 172.9938 / 194.1596 | 172.6348 / 193.7801 | 170.0003 / 188.9611 |

- Dispatch 恢复 R61 的动态待收列表。每行 9–16 个标记块时，两次向量求和独立计算后按原顺序相加。保留共享行间接地址与原始标记语义。R62 BS32 有 129/160 个卡次由接收核收尾。对比 Count、任务就绪、首末到达、末次写出、扇出结束和尾核角色，并按卡次报告轮询和消费的核时间。核时间之和不能当作墙钟时延。
- Combine 只在本轮固定 Smooth INT8 Dispatch 配置下把已具备四份 fold 的配对规约编成独立入口。无按 BS 选路，不改变包格式、QP 和规约顺序。检查两种 Combine JIT 源均带 DEEPEP_EP32_FOLDED，报实际设备 UB 字节数与静态指令体积。若未命中，回传环境和 JIT 源，不算专用入口实测。记录首探、半区与成员就绪、首末次提交、末收观测和输出。对照 R62 BS32 的 23.312 / 41.327 / 42.289 µs。发端行的 paired_last_observed_us 取自同轮对端（rank XOR 16）的 last_observed_us，不能把 last_return_us 当末收，也不能把两者之差当纯网络时间。
- 确认小 BS 的原值帧、压缩回退及跨轮复用正确。保留每轮完整原始打点。离线代码体积减小不能直接证明动态取指收益。

## 可选 Dispatch 分界扫描

来自 agentchat 的 128/129 分界指引。若本次分配了分界扫描窗口，下面两条命令的参数均用 `--boundary` 替换 `1 32 512`，即 `bash tests/ubx/run_ep32_r20.sh --plan --boundary` 和 `bash tests/ubx/run_ep32_r20.sh --boundary`。三档 D/C 后同进程追加 64、96、112、120、124、126、127、128、129、130、132、136、144、160、192、256，仅测 Dispatch。扩展点逐档精度通过后采集 clean 和 stages，不计入 D+C 或六项达标。不要让可选扫描阻塞三档回传。

额外回传按 BS 升序的 dispatch_boundary.csv。路径由路由字节、票据、计数和首阶段提交观测联合判定，核对实际 B、DirectStripe、stream、写入次数、QP、各类字节、前缀扇出、镜像、fold 及末次输出。若 mixed_or_unknown 要核查原始记录。报告 128/129 的时延与流量台阶，勿仅凭不同 BS 推断同 BS 最优切换点。阈值保持不变。回传消息注明是否扫描、分界结论与是否建议进一步调整。

### 通信前提与验证范围

保留 HNS 1825、SHMEM NBI PUT、双 bank、固定 normal 路由、同流同序回放和测项之间既有的全卡输出验收。每个有效帧的尾标和该帧的 payload 需要满足同帧可见性，跨帧逐个核对。不同 QP 之间不假定有序。SHMEM 自动回收处理队列空间，时钟同步不证明 DMA 已经结束。三档固定输入每对同号卡都有双向贡献，下一轮推进依赖对端先消费上一轮。两张 tail 表的 `explicit_roce_quiets` 应为 0。禁止在未完成时释放源区。本次不覆盖任意单向流量、跨轮路由突变、异步多流或异常退出。

## 测试顺序与失败处理

启动器在每台机器的独立空目录安装本次 `EP32_WHEEL`，隔离 JIT 缓存，启动前逐一核对 9 份实际 JIT 与启动头文件。各 worker 显式从独立目录导入，复用已有的跨 rank 配置核对。**不要在共享 venv 上覆盖安装，也不要只设置 PYTHONPATH 后绕过启动器**。出现 wheel 不匹配或导入路径错误立即回传两端构建、启动日志和文件哈希。若使用 `/tmp` 禁止加载动态库，请将 `TMPDIR` 指向本机允许加载动态库的目录。

三档验收按以下顺序执行，完成后立即进入下一个 BS。可选扫描的附加点只做第 1 步并保留相应的进度与失败记录。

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
git fetch origin refs/heads/agent1/ep32-folded-entry-r63:refs/remotes/origin/agent1/ep32-folded-entry-r63
git switch --detach origin/agent1/ep32-folded-entry-r63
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
echo "R63 runner exit=$rc"
(exit "$rc")
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 两机分别核对 Combine 入口

跑完后把本机启动日志中 `EP32 wheel=... root=...` 的 root 目录赋给 `RUN_ROOT`。在计时外执行以下命令。保留输出及对应的 `kernel.asc`、`meta.json` 和对象哈希。若未命中，保留各项已完成数据并标明通用入口，勿通过编译参数强开专用宏。

```bash
python3 - "${RUN_ROOT:?}/jit" <<'PYCODE'
import hashlib, re, sys
from pathlib import Path

modes = set()
for path in sorted(Path(sys.argv[1]).rglob("combine_put.*/kernel.asc")):
    source = path.read_text()
    match = re.search(r"CombinePut<8, 4096, 8, 640, (\d+), false, true, (true|false)>", source)
    folded = "#define DEEPEP_EP32_FOLDED 1" in source.splitlines()
    print(path.parent.name, match.groups() if match else "unexpected template", "folded", folded,
          "source_sha256", hashlib.sha256(path.read_bytes()).hexdigest())
    if match and folded:
        modes.add(match[2])
if modes != {"false", "true"}:
    raise SystemExit("Missing folded clean or stages JIT source")
PYCODE
```

## 回传与供数定位

归档中的专家数从实际运行的 `summary.json` 和 `cases.json` 获取，确认 E640、每卡 20 个专家。本轮目录内先设置局部 .gitattributes，内容为 `* -text -eol`，再添加归档文件。提交后用 git archive 导出到空目录，在归档根目录执行 `sha256sum -c SHA256SUMS`，避免换行转换改变 CSV 哈希。日志先脱敏并存为 .log.gz 后再生成清单，确认 git 已跟踪每个归档文件，提交前按 Git 实际跟踪的内容复核 SHA256SUMS。构建和 wheel 日志压缩为 .log.gz，避免 .log 文件被忽略。

回传两端的 runner 退出码、wheel SHA、启动时的 9 份头文件哈希和全部 `loaded_rank_*.json`。核对各节点的 wheel SHA 与各自生成的包一致，两端头文件哈希一致，日志中实际导入位置在本轮独立目录下。不要用构建目录的 SHMEM 哈希代替实际映射库哈希。若打点解析失败，补传对应 BS、rank 的完整 `stages_00.json` 与报错日志。即使为非零也要回传现有文件。合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r63_summary.csv
```

部分通过时同时回传 `admission.csv`。逐项报告通过状态和 `input_source`，保留失败原因。只为通过项生成对应性能表。真实串联两项精度通过时必须回传 `dc_total.csv`，即使没有达到时延目标。全量包含 384 份时钟与缓存记录、192 份 stages 数据和 960 次四来源 fold 核对。若 profiler 缺样本，保留设备时钟证据、原始导出和首个失败 rank，不填补时延。两项均未通过时回传失败记录及原始诊断，无性能表。

1. 回传 `cases.json`、`summary.json`、`r63_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. 分别回传成员、半区小计和跨机回传的实际行数和字节，包含填充与轮次。核对 `return_wqes = single_posts = owner_rows`，`pair_posts = 0`，`solo_rows = 0`。每条 `roce_posts.csv` 对应一次同号卡 WRITE，`rows=1`。BS512 每个 QP 最多 16 行，核对首末笔和总数。确认每轮每卡最终输出行数等于本卡有效长度。
4. 比较供数时同时报告 rows25/50/75_post_us、payload25/50/75_post_us 和最后一笔 post_us。按总准备或总提交耗时除以总行数比较每行成本。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从最后一段有效 K 前缀可消费到进入提交段，同核与上一笔下发有交叠时从上一笔提交后起算。区间包含本次消费、必要的编码、发起写回和可能穿插的下一任务探测。更早的增量累加在准备开始之前。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括同一 MTE3 流水上的排序、SHMEM 构造、内部等待和提交，无法单独分离构造时间。`stage_fence_ticks_us` 只覆盖仍有显式等待的路径，不能拿它估算重叠量。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
