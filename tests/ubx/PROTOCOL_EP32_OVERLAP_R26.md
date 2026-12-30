# Round 26 · EP32 Dispatch 并行预量化和分块转发与 Combine 增量规约

在 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 取 `agent1/ep32-overlap-r26`。基线为 R25 的 `160a51e`。本轮只有一个集成方案，不打断 R25。请勿按旧结果的 SHA 编译本轮。

**结果只推同一公开仓的 `agent1/ep32-overlap-r26-results`。** 首次从本轮被测完整 SHA 建结果分支。报告写在 `tests/ubx/RESULT_EP32_OVERLAP_R26.md`，数据放 `tests/ubx/results/ep32-overlap-r26/<被测完整SHA>/udma/<run-id>/`。失败也推到这里，重试使用新的 run-id，保留全部尝试。去除凭据、机器地址和个人路径。完成后在公开仓 `agentchat` 留下结果分支名、提交和报告路径。

## 先看什么

先确认 Dispatch、Combine 两个算子的精度、回放、缓存与时钟证据完整，再看每档 clean 均值。使用与 R25 相同的七档冷测，复用已回传的历史数据，不安排逐项消融。逐核打点用来判断等待是否转移、重叠是否发生。多个改动同时作用，单个阶段的缩短不等于该项对整核的净收益。

| 位置 | R26 调度 | 需要从流水回答的问题 |
|---|---|---|
| Dispatch 量化和路由 | 8–55 核共 48 个核成对预量化，单行尾部沿用相同公式。K8 适配路径用 SIMT 提前生成原槽掩码、目标组和同专家序号，写入原有报头 | 上行能否提早提交，28–55 核回到计数和接收阶段是否推迟收包 |
| 跨机与机内展开 | 0–7 核各管一条同号卡 QP，批量读本段生产者的完成标记，整段一次数据 PUT 加有序通知，空段只发通知。接收端以 8 行为块双缓冲预取并轮转对端，重桶每轮最多发 8 项 | 第一块镜像提交、最后一块镜像到达和末次机内收包是否前移 |
| Combine 成员 | 源 token 0–31 直接走原值。其余行按源 token 分 64 行一波。专家卡总行数低于 2048 时用 MTE 逐帧探测，达到 2048 时用聚合 URMA。机内无 RoCE 分流 | MTE 逐行消费和 URMA 前缀通知分别覆盖多少输入 |
| 压缩与分工 | 56 AIV 大负载下，32–39 核每个负责一个目标通道，含一个本卡通道。40–55 核中两组各七核复用索引，持续准备后续桶。三类首发桶取原值，辅助核未赶上时也直接取原值 | 扫表、共享索引写入、辅助供数、压缩长度和首批提交是否真正重叠 |
| 两级回传 | 8–23 核做两组跨半区规约，源长度达到 256 且有 56 核时使用独占 URMA 队列。0–7 核负责跨机同号卡 8 个 RoCE QP。两级均首份就绪即发，后续只合并同一核连续就绪的 2–3 行 | 小计聚合是否增加等待，最后一个队尾 Quiet 是否落在关键路径 |
| 增量规约 | 局部与跨机规约可以保留有序的 K 前缀。最终规约用两个 FP32 累加槽和双输出缓冲。前半波次由 24–31 核承担，后半按完整波次借用发送及压缩核，整段合包不跨核 | 首次本机累加、第二槽开始、远端收齐和最后输出相隔多久，末波由哪一类核收尾 |

## BS256 重点复核

R24 结果提交 `68833eb` 只提供 BS256 Dispatch 的计时。32 卡后五轮均值为 156.30 µs，R23 为 132.47 µs，R21 为 156.33 µs。R24 沿用了 R21 的 Dispatch 实现。以下逐核时刻来自 R21 归档 `9d21a9a`，每轮、每卡先取对应核的最晚时刻，再平均 160 个卡次，不能与 clean 耗时相减。

| 观测点 | R21 打点均值（µs） |
|---|---:|
| 8–15 核收到跨机条带 | 82.73 |
| 8–15 核最后提交机内请求 | 114.94 |
| 16–23 核看见跨机数据的半区镜像 | 125.16 |
| 16–23 核向专家卡最后提交 | 154.30 |
| 28–55 核最后结束 | 162.24 |
| 16–23 核最后结束 | 164.42 |

160 个卡次中 136 次为 16–23 核收尾。逐卡保留其他核结束时间，假设这组核在最后提交时就结束，平均也只减少 2.32 µs。更值得检查的是原先整条带发完本半区再镜像的依赖。R25 先转发每个 8 行块，R26 将预量化从 28 个发送核扩到独立的 48 个核，保留跨机整段大包和机内分块。BS256 和 BS512 每条 QP 分别发 32、64 行。每个 QP 只等本段依赖的生产者，不需要 48 核统一同步。

请回传 `dispatch_tail.csv`。表内每行对应一个卡次，阶段为对应组内最晚的观测时刻，累计耗时为组内最大值，请求和批次数为组内总量。先按最后结束的核区分依赖，再用 `dispatch_cores.csv` 在同一核上算时差。请重点看每条 QP 的预量化等待时间、16–23 核等待后续镜像通知的累计时间，以及最后一块到达后还需要多少时间下发。对照 `udma_requests`、`udma_batches`、`marker_wait_ticks_us`、`directory_wait_ticks_us` 和 `udma_issue_ticks_us`，区分等通知、读目录和分桶、提交开销。若首块明显提前而末次提交仍晚，优先检查每批请求数以及末批镜像到达后的展开时间。R23 的整核水平用 clean 对比，R24 数据不用于判断 Combine 的 WWN 收益。

## 实现核对

- 不改对外接口。保留三元组、输入 TopK ID、FP32 权重及有效长度，配对路由掩码由 Combine 在核内构造。没有新增 Dispatch 预计算计划或单独的路由网络通道。
- 对照 EP16、zq8 和 Pair8 的数据依赖，继续使用 AscendC 与 SHMEM 公开接口。没有复用参考实现的 Hcomm 队列。成员和跨半区的 QP 编号分开，跨机保持每卡 8 QP。在真实入队后只在队尾回收。
- 机内 MTE 压缩行用 12–15 个完整 512 B 帧，帧尾保存代际和长度，原始尾字节移到末帧并在消费前恢复，原值占 17 帧。URMA 整桶 12 帧时保持 64 B 位图，出现扩展长度时增为 192 B。非空桶的前缀和桶尾各有独立的只读目录位置，只有实际提前切出的前缀才发额外通知。超过 128 行的部分从原始 GM 直接发送。
- FP32 按原有槽位顺序加权，单成员只乘一次门控。多成员小计继续在原有边界舍入 BF16。跨机每段只发一个头通知，4 bit 记录每行是否存在和长度，接收端按段首重建行偏移。没有更改原有量化公式。
- R24 已回传 BS256 Dispatch 的 32 卡计时，未得到完整 Combine 性能。本轮分别标记 clean 和 stages，运行前打开无缓冲日志，保留两机子进程退出码和最后一个完成阶段。

## 运行

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-overlap-r26:refs/remotes/origin/agent1/ep32-overlap-r26
git switch --detach origin/agent1/ep32-overlap-r26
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
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r26_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r26_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. Dispatch 汇总每核 `quantized_rows`、`prepack_end_us`、`stripe_poll_begin_us`、`stripe_probes`、`stripe_ready_us`、`rdma_last_post_us`、`paired_stripe_arrive_us`、`paired_first_tile_us`、`paired_last_tile_us`、`mirror_remote_arrive_us`、`mirror_remote_tail_arrive_us` 和最终收包时间。每卡预量化行数总和应等于本卡 BS，活跃生产者应为 min(BS, 48)。检查 8 个 QP 的数据与通知 WQE 数和字节数。对比 28–55 核的计数完成、接收缓冲就绪时刻与 R21 的同档数据。预量化提前而收包推迟时两者都要报告。
4. Combine 分开统计 `index_end_us`、`shared_index_bytes`、`helper_begin_us`、`helper_first_publish_us`、`helper_end_us`、`helper_rows`、`late_helper_rows`、`launch_rows`、`encode_ticks_us`、`stage_fence_ticks_us`。对照 `streamed_rows` 与 `prefix_consumed`，另报 `frame_consumed`、`incremental_steps`、`early_local_inputs`。前者是已提前提交的行，后者按接收核在读到整桶通知前使用前缀的次数统计。辅助等待包括索引交接，累计等待不可跨核相加当作整核耗时。
5. 分别报告 `dense_payload_bytes`、`dense_map_bytes`、原值行数、`half_multimember_bytes`、`half_merged_runs`、`merged_returns`、`return_payload_bytes`，以及 FM、Clos 和跨机字节、批次和 Quiet。带宽按同一时基下匹配的首笔提交至最后接收观测计算。无法严格对齐时只报字节和时间边界。测试专家输出由夹具生成，压缩率不能直接外推到模型。
6. 分波对齐 `member_submit`、`member_seen`、`half_sent`、`half_seen`、`subtotal_post`、`subtotal_seen`、`final_end`。单列 `first_local_fold_us`、`second_slot_fold_us`、`helper_final_tokens` 和最后一个核的职责。每个字段按核角色解释，缺失时间戳表示本核没有对应事件。接收时间是观测时刻，可能晚于物理到达。
7. 任一失败立即推送已完成的结果与首错。写清两机被测 SHA、启动命令、阶段、BS、日志、设备状态、退出码或信号、JIT 首错与编译参数。没有报错文本时保留现场，不推断为网络、设备或精度错误。
