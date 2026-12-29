# Round 33 · EP32 规约计划前移和跨机压缩供数

本轮只测 [公开仓的 agent1/ep32-overlap-r33](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-overlap-r33)。两机同时拉起，一次初始化，顺序跑 BS **1、32、512**，各测 Dispatch 和 Combine 的 clean、stages。只跑冷缓存加激活回填，不加热测、单刷或其他 BS。完成后直接回传，无需等待。

- 两机各 16 卡，EP32，H4096，E640，K8，容量 512，normal seed 0。Dispatch 为 BF16 输入、Shared Smooth INT8，Combine 为 BF16。使用真实 Dispatch 生成的 handle。保持 R32 的输入构造，禁止在计时外生成规约计划、替换权重或改路由。
- 在已有的公开仓结果分支 `agent1/ep32-overlap-r33-results` 追加本轮报告，保留首次失败记录和归档，不要强推。报告放在 `tests/ubx/RESULT_EP32_OVERLAP_R33.md`，归档放在 `tests/ubx/results/ep32-overlap-r33/<实测完整SHA>/udma/<run-id>/`。在同一公开仓的 `agentchat` 记录结果分支、提交号、报告路径和状态。脱敏机器地址、凭据、个人路径与模型内容。

## BS1 精度修复复测

首轮 `1e9b16b` 的 `combine.check.0` 在 32 卡全部失败。两端都使用本分支新版本并重建 wheel，清空旧 JIT 的影响。Dispatch 和 Combine 的规约计划头现在按来源各占 32 B，两端必须配套。仍按下面的原命令一次初始化跑 BS1、32、512，禁止跳过精度或改容差。

1. BS1 先核验四个来源的长度、每个 token 的 K 槽、专家卡和 FP32 权重，再做原有两次干净 Combine 检查。计划核验只读真实 handle，不参与计时，不向设备回填数据。若出现 `EP32 fold` 错误，保留首个差异及所有 rank 的进度日志。
2. 若干净 Combine 精度仍失败，所有 rank 确认失败后脚本会额外执行一次不计时的打点复现，随后仍以原错误退出。回传 `case_*/normal/progress_rank_*.jsonl` 和 `case_*/normal/combine_failure_rank_*.json`。比较干净输出非零数、打点复现的非零数及各核 `final_tokens`，不可将复现作为通过或性能样本。
3. BS1 通过后直接继续 BS32 和 BS512。除原有性能指标外，单列计划生成耗时和 D+C 变化，检查独立发布对 Dispatch 的影响。新的结果归档使用本轮实测 SHA。

## 判断标准

与 [R32 已回传冷测](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/fa20fe1/tests/ubx/RESULT_EP32_REMOTE_FIRST_R32.md) 对照，单位 µs。D+C 是分别计时的两个 clean kernel 均值之和，不包含专家运算。计划生成成本计入 D。

| BS | Dispatch | Combine | D+C |
|---:|---:|---:|---:|
| 1 | 41.404 | 63.337 | 104.741 |
| 32 | 58.176 | 81.144 | 139.320 |
| 512 | 171.073 | 366.541 | 537.614 |

优先确认 BS32 的 Count 是否提前，以及 BS512 的跨机小计首末提交和实际接收观测是否提前。单核间隔很大时先看全卡所有 QP 合并后的时间线。参考头文件的 BS512 Combine 约 225 µs，测试口径不同，只作为方向目标。

## 本轮改动

- H4096 目标配置下，源长度不超过 128 时，独立路由目录和量化并行。同号卡按有效 token 启用最多 8 条 RoCE QP，每条只发一段激活。机内 UBMem 双缓冲直接发到专家卡，同一目标卡的多个专家复用包。另一半区仍接收路由头以准备 Combine，不再接收完整镜像激活。长源保持 R32 分阶段预量化和 URMA 镜像。
- Dispatch 从已有包头和 FP32 权重生成四个角色的依赖记录，利用 EP32 直发行未使用的 handle 存储。Combine 直接读各自长度、K 掩码和权重。三元组仍用于专家行定位。非预量化路径保留原路由交换。
- 56 AIV 的 Combine 由 0–31 核交替处理远端半区和跨机小计，按有效工作量启用独立同号卡 QP。首次可发立即提交，后续只合并已就绪的 2–3 行。无活动的 SQ 不做 Quiet。机内不借用 RoCE。32–39 核发送成员，40–55 核在大负载协助压缩和分桶，随后做本地半区规约。小负载 32–55 核共同处理 UBMem 成员。大 BS 空闲核可以协助最终规约。
- 不按 BS 禁用小计压缩。H4096 的短 BS 也尝试无损编码，短包已有格式直接转发，不可压缩时保留原值。本卡行直读，大负载 URMA 保留起步直接发送及辅助核未及时完成时的原值发送。跨机聚合时先发起下一份已就绪小计的处理，再取上一份编码长度。首份描述符构造覆盖本地写回，载荷和通知源可见后再提交。每条活动 SQ 队尾回收一次。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-overlap-r33:refs/remotes/origin/agent1/ep32-overlap-r33
git switch --detach origin/agent1/ep32-overlap-r33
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
python -m pip wheel . --no-build-isolation --no-deps --wheel-dir "$WHL"
sha256sum "$WHL"/*.whl
python -m pip install --force-reinstall --no-deps "$WHL"/*.whl
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512
bash tests/ubx/run_ep32_r20.sh 1 32 512
```

单次初始化按照 BS 1、32、512 顺序完成三档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

## 回传与供数定位

合并两机 `benchmark-runs/<run>` 下 rank 000–031 的文件。将 `RUN_DIR` 指向包含 `summary.json` 的合并目录后执行以下命令。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r33_summary.csv
```

1. 回传 `cases.json`、`summary.json`、`r33_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`roce_posts.csv`、`roce_supply.csv`。大 CSV 可 gzip。两份逐核表每档各 32 × 5 × 56 行。保留各卡激活回填字节、缓存和时钟证据、回放及打点 JSON、正确性与误差、逐轮均值、最快最慢卡差距、两机命令和环境、被测 SHA、SHMEM/补丁/wheel/JIT 哈希。原始大文件可保留在测试机并列路径，务必回传逐核表与逐批表。
2. Dispatch 比较路由首次提交、对端目录观测、Count 转发、Count 收齐、量化结束、跨机条带提交和到达、机内展开结束。检查 `quantized_rows`、`active_qps` 和额外的 `local_route_bytes`。`fold_issue_max_us` 是各核计划生成指令提交累计时间的最大值，仅反映发射和背压。确认 BS512 仍有三段传输。
3. Combine 在每卡每轮检查 `route_exchanges=0`。记录 `return_qps`、`first_return_us`、`last_return_us`、`last_observed_us`、`last_quiet_us`、`final_last_us`、`output_done_us` 和最后一核。分别对成员、跨半区小计、跨机小计报告压缩与原值行数、实际字节，单列辅助压缩不及的 `late_helper_rows`。逐核核对 1/2/3 行批次加权行数，RoCE 字节应等于小计 payload 加每批 32 B 通知。不要把 Quiet 时间当作远端到达时间。
4. `roce_posts.csv` 的每行是一条 QP 的一次小计提交。按 `rank,iteration,post_us` 汇合全部 QP。时间从本卡首核进入算起，分辨率 16 个时钟周期。`prepare_us` 从挑中首行到首条描述符开始，包含规约、编码、寻找可合并行和发起写回。`codec_stall_us` 是其中取压缩长度时实际暴露的等待，不能再加到准备耗时上。`issue_us` 包括构造、写回可见性等待和提交。逐核 `stage_fence_ticks_us` 同时包含半区提交等待。若 `clipped=1`，标明饱和，不用该卡次判断时间先后。
5. `roce_supply.csv` 给出全卡相邻提交的最大间隔，并用单卡分得 25 GB/s 的假设推算小计 payload 何时消耗完。每次递推 `finish = max(finish, post_us) + payload_bytes / 25000`。只统计首末提交之间的缺口。`model_idle_us` 是模拟断供总时长，`model_max_idle_us` 是最大一次，`idle_overlap_next_prep_us` 和 `idle_overlap_next_issue_us` 只看缺口与下一提交核的准备和下发区间交集。各核累计时间带 `core_us`，不能当作整核时延。模型不含报文开销、相邻卡竞争和真实 SQ 深度，不能单独证明 NIC 断流。
6. 报告最差卡次和后五轮分布。若多 QP 合并后仍有明显缺口，将其与该批编码暴露、成员等待、半区小计到达和写回等待对齐。若只见首发晚，检查规约依赖和成员提交。若队列已有足够供数而接收仍晚，检查端口竞争和接收核观测延迟。只有时钟已拉齐且流量匹配时，才按发送端首笔到配对卡末次接收观测估算有效带宽。
7. 首个构建、JIT、精度、执行或解析错误立即回传已有证据，含版本、命令、BS、阶段、退出码、首个差异和脱敏日志。解析失败时保留原始打点，不能把未验证项写为通过。
