# Round 27 · EP32 Dispatch 跨机 RDMA 与机内 URMA 全量镜像

使用 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-full-mirror-r27`。承接 R26 `543f487` 的 48 核预量化、8 个跨机数据 QP 和全部 Combine 优化。本轮只改 Dispatch 的 URMA 镜像路径和对应打点。若 R26 已启动，让它跑完，避免两轮争用设备。若还没启动，优先测 R27。每轮独立记录完整 SHA，不能把两版数据放进同一个测试目录。

**结果只推同一公开仓 `agent1/ep32-full-mirror-r27-results`。** 首次从被测完整 SHA 建结果分支。报告写入 `tests/ubx/RESULT_EP32_FULL_MIRROR_R27.md`，数据放 `tests/ubx/results/ep32-full-mirror-r27/<被测完整SHA>/udma/<run-id>/`。失败立即回传首错，重试保留原记录。去除凭据、机器地址和个人路径。完成后在公开仓 `agentchat` 留下分支、提交、报告路径。

## 调度与对照

以源卡 0 为例。8–55 核把每行 BF16 输入按 Shared Smooth INT8 量化一次，保留其原始路由。0–7 核各自等本段生产者完成，同一份连续数据先发给跨机 16 卡，再提交给机内 8 卡，两个方向之间不等待完成。16 卡收到完整条带后直接向 24 卡镜像。四张卡分别在各自 8 卡范围内按实际路由展开。每个有效专家槽仍只产生一行，不重复量化或跨机搬运。

在 H4096、K8、56 AIV 下，源长度至少 32 时启用整段 URMA 镜像。8 条本机和 8 条跨机来数的镜像队列各自一条数据请求、一条同队列有序通知。通知直接读取当前条带已有的发送或接收标记。每个队列由一个核提交，在队尾回收。没有新增暂存拷贝、额外的通知源写入或逐块等待。更小输入仍走原有 MTE 路径。机内向具体专家卡的分发保留按路由筛选、8 行双缓冲和批量提交。Combine 保持 R26，不做机内 RoCE 分流。

| 核 | 关注的区间 | 要回答的问题 |
|---|---|---|
| 0–7 | `rdma_last_post_us` 到 `local_mirror_post_us` | 本机镜像是否紧跟 RDMA 提交，期间没有等待远端完成 |
| 8–15 | `paired_stripe_arrive_us` 到 `paired_mirror_post_us` | 对端收到跨机条带后，转发前还花多久 |
| 16–23 | `mirror_remote_arrive_us` 到 `udma_last_submit_us`、`udma_quiet_end_us` | 收齐整段才展开的代价能否被更早发出镜像抵消 |
| 28–55 | `prepack_end_us`、`recv_count_end_us`、`receive_buffers_ready_us`、`rx_last_ready_us`、`end_us` | 借核预量化是否推迟收包，是否被下游规约或拷贝限制 |

按同一卡、同一核、同一轮计算阶段差值。`dispatch_tail.csv` 是每卡每轮的组内最晚时刻，组内最大累计耗时和请求总量。不能用跨卡未对齐时间戳相减。最后提交后若只节省很少整核时延，应先检查镜像到达和专家展开，再检查 Quiet。

## 需要确认的收益与代价

R24 仅回传 BS256 Dispatch，32 卡后五轮均值 156.30 µs。R23 为 132.47 µs。R21 与 R24 采用同一 Dispatch，R21 逐核数据中 136/160 卡次由 16–23 核收尾。以 R21 的实际路由和 4608 B 行距计算下表，每卡包括本机与跨机来数两组镜像，不含 32 B 通知。R27 数值是静态推算，不能写成真机结果。

| BS | R21 镜像数据请求均数 | R27 预计请求数 | R27 预计额外镜像流量 |
|---|---:|---:|---:|
| 256 | 48.47 | 16 | 0.163 MiB |
| 448 | 72.00 | 16 | 0.275 MiB |
| 512 | 80.44 | 16 | 0.314 MiB |

优先检查 BS256 是否追回约 23.83 µs 的差距，再看 BS448、512。若 R26 已测，先以其同档数据作直接对照。R21、R23 和 R24 与本轮有多处差异，不能仅凭整核耗时归因于一个改动。

## 运行

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-full-mirror-r27:refs/remotes/origin/agent1/ep32-full-mirror-r27
git switch --detach origin/agent1/ep32-full-mirror-r27
git rev-parse HEAD
unset EP32_LINK_PROBE_LIB
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
git submodule status third-party/shmem
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
python -m pip install -r requirements-build.txt
python scripts/build_shmem.py
WHL="$(mktemp -d)"
python -m pip wheel . --no-build-isolation --no-deps --wheel-dir "$WHL"
sha256sum "$WHL"/*.whl
python -m pip install --force-reinstall --no-deps "$WHL"/*.whl
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan 1 32 64 128 256 448 512
bash tests/ubx/run_ep32_r20.sh 1 32 64 128 256 448 512
```

单次初始化按照 BS 1、32、64、128、256、448、512 顺序完成七档。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

本分支启动脚本在冷测完成后为每档追加一组 `combine_unflushed`，复用同一批专家输出和 handle，保留相同预热、图回放和时钟同步，仅略过刷缓存与激活回填。单列诊断结果，禁止混入冷测均值。若冷测增幅同时大于 5 µs 和 20%，或 BS1、32 增加大于 3 µs，报告中单列 L2 专项，后续按专家输入、压缩暂存、收件区、局部结果、标记轮询检查预取和读写策略。该对照包含 ICache 差异。

## 回传

合并两机的 `benchmark-runs/<run>` 目录，完整保留 rank 000–031。设置 `RUN_DIR` 指向合并后包含 `summary.json` 的目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r27_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r27_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. Dispatch 先检查每卡 `quantized_rows` 总和等于本卡 BS，`prepack_workers` 等于 min(BS, 48)。报告每个 QP 的 `stripe_poll_begin_us`、`stripe_probes`、`stripe_ready_us`、`rdma_last_post_us`、`rdma_payload_bytes` 和 `rdma_wqes`。从 28–55 核给出收 Count 和接收缓冲就绪时刻。按前面的核角色表检查镜像时刻。按角色汇总 `mirror_payload_bytes`、`udma_mirror_runs`、`udma_requests`、`udma_batches`、`directory_wait_ticks_us`、`udma_issue_ticks_us` 和 Quiet 区间。对照 R26 时，R27 的一次跨机来数镜像提交同时对应 R26 的首块与末块提交，整段观察到齐对应 R26 的末块到齐。禁止把首块与整段到齐当成同一口径。
4. Combine 分开统计 `index_end_us`、`shared_index_bytes`、`helper_begin_us`、`helper_first_publish_us`、`helper_end_us`、`helper_rows`、`late_helper_rows`、`launch_rows`、`encode_ticks_us`、`stage_fence_ticks_us`。对照 `streamed_rows` 与 `prefix_consumed`，另报 `frame_consumed`、`incremental_steps`、`early_local_inputs`。前者是已提前提交的行，后者按接收核在读到整桶通知前使用前缀的次数统计。辅助等待包括索引交接，累计等待不可跨核相加当作整核耗时。
5. 分别报告 `dense_payload_bytes`、`dense_map_bytes`、原值行数、`half_multimember_bytes`、`half_merged_runs`、`merged_returns`、`return_payload_bytes`，以及 FM、Clos 和跨机字节、批次和 Quiet。带宽按同一时基下匹配的首笔提交至最后接收观测计算。无法严格对齐时只报字节和时间边界。测试专家输出由夹具生成，压缩率不能直接外推到模型。
6. 分波对齐 `member_submit`、`member_seen`、`half_sent`、`half_seen`、`subtotal_post`、`subtotal_seen`、`final_end`。单列 `first_local_fold_us`、`second_slot_fold_us`、`helper_final_tokens` 和最后一个核的职责。每个字段按核角色解释，缺失时间戳表示本核没有对应事件。接收时间是观测时刻，可能晚于物理到达。
7. 任一失败立即推送已完成的结果与首错。写清两机被测 SHA、启动命令、阶段、BS、日志、设备状态、退出码或信号、JIT 首错与编译参数。没有报错文本时保留现场，不推断为网络、设备或精度错误。
