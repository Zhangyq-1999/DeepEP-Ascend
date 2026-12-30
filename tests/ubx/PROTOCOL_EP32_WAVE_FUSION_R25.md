# Round 25 · EP32 分块 Dispatch 与压缩小计回传

从公开仓 [DeepEP-Ascend](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-wave-fusion-r25` 取代码。R25 从 R22 的 `ab9cedf` 继续，合入了 R23 的分块转发和连续回传思路。R24 逐行 WWN 是独立对照，本轮用按发送卡、来源半区和波次共享的格式位图及有序通知。先完成已在跑的测试，无需复测历史基线。

**结果只推同一公开仓的 `agent1/ep32-wave-fusion-r25-results`。** 首次从被测完整 SHA 新建结果分支，后续保留所有尝试。报告放 `tests/ubx/RESULT_EP32_WAVE_FUSION_R25.md`。数据放 `tests/ubx/results/ep32-wave-fusion-r25/<被测完整SHA>/udma/<run-id>/`。移除凭据、机器地址和个人路径。不要将结果推到代码分支、私仓或主线。

## 这轮要验证什么

1. Dispatch 全量并行预量化，成对处理 Smooth INT8，尾行单独处理。跨机按 token 发送至同号卡，机内从源长度 32 起尝试 URMA，按 8 token 镜像、双缓冲和 SIMT 分桶转发。记录 BS32、64、128 实际命中的链路。
2. Combine 保留机内 2×8、跨机同号卡 8 QP，无机内 RoCE 分流。直接读取三元组、原始路由和 FP32 权重，配对卡交换及解码计入算子。源 BS 1、2、3–4 对 H 分别切 8、4、2 片。源 token 编号小于 32 的机内成员直接写原值槽。其余成员按 64 token 分波，SIMT 建立有序行索引。共 56 核时，0–7 做跨机规约与回传，8–15、16–23 负责两类跨半区小计，24–31 做最终规约，32–55 分三组处理本卡、3 个 FM 和 4 个 Clos 对端。
3. 机内成员按本卡专家行数达到 2048 选择 URMA。先从原始 GM 发出首波的三类成员，辅助核并行准备后续组。发送核只查一次辅助结果，未就绪时直接从原始行发，不能等待或重复发送。主核三槽编码，连续压缩行先发 8 行的前缀，后续每 16 行滚动下发，桶尾合并提交剩余数据、位图和 SO。每个非空桶仅发布一次就绪，全原值桶不传格式位图。每条用过的 SQ 仅在末尾 Quiet。超出 160 行编码预算和无法压缩的行走原值。
4. 跨半区多成员按固定 K 序用 FP32 加权累加，再按最近偶数舍入到 BF16。源 BS 大于 32 时用 EP16 七项字典无损编码，H4096 命中发 6144 B，未命中发原始 BF16 的 8192 B。小 BS 直接发 BF16 分片。单成员尽量沿用原包，权重只乘一次。编码对 **BF16** 保真，从 FP32 小计舍入到 BF16 会改变部分结果。必须保留原有精度容差，检查首次执行及连续回放，不能放宽阈值。若精度失败，请记录源 rank、token、K 槽、专家分布、预期值、实际值和误差。
5. 半区及跨机规约核在本核当前波的最多 8 个 token 内按依赖就绪顺序推进，保持每个 token 的加法顺序。跨机已有小计可直接转发，需重新合并时源 BS 大于 64 才重编码。每条 QP 首份可发结果立即提交，后续只合并连续且已就绪的 2–3 行，分离输出槽位让 MTE3 写回覆盖下一行计算。每批数据和有序完成通知一起提交，队尾一次 Quiet。最终规约仍按本核 token 顺序读连续包。

## 对照口径

R23 的 `ad63ddd` 已在 [结果分支](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/9225b07/tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md) 完成六档冷测。两列单位均为 µs。R23 走机内 MTE，本轮同时调整了传输、压缩和调度，整核差值不能单独归因于小计压缩。

| BS | Dispatch | Combine |
|---:|---:|---:|
| 1 | 37.80 | 61.14 |
| 32 | 44.26 | 115.47 |
| 128 | 83.77 | 163.97 |
| 256 | 132.47 | 234.78 |
| 448 | 201.87 | 342.74 |
| 512 | 227.07 | 378.69 |

## 运行

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
git fetch origin refs/heads/agent1/ep32-wave-fusion-r25:refs/remotes/origin/agent1/ep32-wave-fusion-r25
git switch --detach origin/agent1/ep32-wave-fusion-r25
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
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r25_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r25_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. Dispatch 按波段核实 `quantized_rows`、`rdma_payload_bytes`、`rdma_wqes`、首末提交、同号卡到达、镜像到达、`udma_batches`、`udma_expert_rows`、`udma_quiet_end_us` 和接收末次就绪。区分预量化、跨机与机内展开的时间。
4. Combine 按卡、轮、对端拆开 FM 和 Clos，记录首末提交、`udma_wqes`、`udma_batches`、`udma_quiets`、`launch_rows`、`late_helper_rows`、`streamed_rows`、`streamed_first_us`、`streamed_last_us`、`member_submit0_us` 至 `member_submit7_us`。比较辅助核发布、发送核探测、`encode_ticks_us`、`stage_fence_ticks_us`、`reuse_ticks_us` 与最后提交。`late_helper_rows` 是供数未赶上而直发的行数，`streamed_rows` 是桶尾前已发出的压缩行，`helper_wait_ticks_us` 是单次探测成本。将首发直送、辅助迟到、编码回退分开。不可把多核累计时间当作串行耗时。
5. 分 `remote_half`、`local_half` 汇总 `half_packed`、`half_raw`、`half_single`、`half_payload_bytes`、`half_multimember_bytes`。等长 BS512 只看多成员小计，旧 FP32 字节数等于多成员行数乘 16384。对照同一口径的实际载荷，标志和其他 Clos 流量另列。小 BS 分片时按分片字节统计。测试脚本使用合成专家输出，不外推线上模型命中率。
6. 按波比较 `member_seen`、`half_sent`、`half_seen`、`subtotal_post`、`subtotal_seen`、`final_end`。对跨机核单列 `partial_send_first_us` 至 `partial_send_last_us`、`packed_returns`、`raw_returns`、`merged_returns`、`quiet_begin_us` 和 `quiet_end_us`，找出最后结束的核及其依赖。接收观测时间包含轮询延迟。链路有效带宽仅可用同一时基下匹配的首次提交到最后接收观测的区间。无法对齐的场景只报字节和时间边界。
7. 失败立即回传首错和已完成数据。保留双机日志、执行命令、源码 SHA、版本、触发 BS、失败阶段和设备报错。若失败于 JIT，补充首个编译错误与编译参数。不同尝试保留各自的 run-id。
