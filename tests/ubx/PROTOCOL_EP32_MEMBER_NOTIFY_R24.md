# Round 24 · EP32 Combine 成员行使用 WriteWithNotify

从公开仓 [DeepEP-Ascend](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-member-notify-r24` 取代码。基于 R21 的 `7b016b0`，沿用该版 Dispatch 和跨机 Combine。R22 链路微基准、R23 镜像分块与本轮独立，请先完成已启动的测试和链路微基准。无需重复跑历史基线。

**结果只推同一公开仓的 `agent1/ep32-member-notify-r24-results`。** 首次从被测提交建结果分支，后续保留历史。报告写入 `tests/ubx/RESULT_EP32_MEMBER_NOTIFY_R24.md`。原始数据放在 `tests/ubx/results/ep32-member-notify-r24/<被测完整SHA>/udma/<run-id>/`。移除凭据、机器地址与个人路径。不要向代码分支或主线提交结果。

## 本轮依据

R21 的 [第 11 次完整运行](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/9d21a9a/tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md) 六档均通过精度和回放。下表为相同冷缓存方法下 32 卡后五轮的 clean 均值，单位 µs。

| BS | R20 Dispatch | R21 Dispatch | R20 Combine | R21 Combine |
|---:|---:|---:|---:|---:|
| 1 | 39.00 | 40.71 | 58.73 | 58.65 |
| 32 | 62.95 | 63.06 | 92.06 | 90.06 |
| 128 | 161.59 | 160.07 | 134.18 | 127.71 |
| 256 | 282.66 | 156.33 | 259.46 | 258.72 |
| 448 | 454.43 | 234.37 | 410.90 | 417.32 |
| 512 | 515.89 | 258.12 | 462.46 | 471.75 |

BS512 在 R21 的打点里，每卡每轮平均发出 3587.6 个机内 UDMA 成员行，分 2417.4 批，每批仅 1.48 行。32 卡 × 5 轮逐卡取最晚时刻后平均，最后一次提交为 133.9 µs，发送核最后结束为 433.0 µs，规约核最后观测到成员为 463.2 µs，跨机末次 Quiet 结束为 470.5 µs。160 个卡次中 120 次由跨机规约核收尾，40 次由最终规约核收尾。Quiet 区间包含在途传输，不能直接算成可删除的时间。先验证逐行 SO 是否限制共享发送队列的推进。

## 唯一的通信实验

- R21 每行发一条 RO 数据和一条 SO 通知，最迟 8 行提交，遇到桶尾即提交。R24 在同一 UDMA 成员路径使用公开 `aclshmemx_udma_qp_put_signal_nbi`，一条 WRITE_WITH_NOTIFY 同时传输数据和 64 位完成字。每行只依赖自己的完成字，未使用跨行保序假设。删除单独的通知源写入和独立 SO 请求。
- 成员完成字低 32 位为轮次，高 32 位为原值、压缩或本地行索引。MTE 和本地成员也使用相同解释，兼容不等长时各卡不同的发送路径。路由、半区及跨机通知保持原格式。压缩数据先完成本地写入，辅助核先发布已完成的位图，源地址保留至队尾回收。未增加逐行 Quiet。
- 仍按专家行数达到 2048 选择 UDMA，关注 BS256、448、512，按实测 `udma_rows` 判断命中。每个发送核保持自己的 QP、三槽编码、64 token 波次、同机 2×8 和单卡直读。跨机同号卡 8 QP，机内无 RoCE 分流。FP32 累加顺序、权重和 BF16 回退保持不变。
- 固定 SHMEM 的公开 WWN 无聚合参数，每行提交一次并请求 CQE。每行 2 个 BB，回收仍按用过的队列在片尾执行。关注逐行提交与暂存可见性开销能否被更短的传输尾部抵消。同步观察发出最后请求和等待回收两个阶段。

## 运行

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
git rev-parse HEAD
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
bash tests/ubx/run_ep32_r20.sh --plan
bash tests/ubx/run_ep32_r20.sh 256 448 512 1 32 128
```

单次初始化先取三档大 BS，然后完成小档回归。两机传入的 BS 顺序必须一致。使用 StaticKernel、ACLGraph、关闭 SuperKernel。每个算子都有独立 clean 和详细打点。每轮同一 stream 先分核读、独立源目标 D2D、CMO 刷 L2，再只预取有效激活，64 KiB NOP 刷 ICache，A5 时钟对齐后立即启动目标算子。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，测 10 次，取后 5 次全 32 卡均值，仅统计目标 kernel。保留输入、输出、回放精度与时钟验证。

本分支启动脚本在冷测完成后为每档追加一组 `combine_unflushed`，复用同一批专家输出和 handle，保留相同预热、图回放和时钟同步，仅略过刷缓存与激活回填。单列诊断结果，禁止混入冷测均值。若冷测增幅同时大于 5 µs 和 20%，或 BS1、32 增加大于 3 µs，报告中单列 L2 专项，后续按专家输入、压缩暂存、收件区、局部结果、标记轮询检查预取和读写策略。该对照包含 ICache 差异。

## 回传

合并两机的 `benchmark-runs/<run>` 目录，完整保留 rank 000–031。设置 `RUN_DIR` 指向合并后包含 `summary.json` 的目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r24_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r24_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel、SHMEM、JIT 源和对象哈希、两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 对照 R21 相同 BS。发送核按卡按轮汇总 `udma_rows`、`udma_batches`、`udma_quiets`、`udma_bytes`、首末提交、`member_submit0_us` 至 `member_submit7_us`、编码、暂存等待、提交耗时及 `udma_quiet_begin_us` 和 `udma_quiet_end_us`。每个有效 WWN 请求对应一次提交。字节统计为载荷与 8 B 通知值，协议头未计入。
3. 对照规约核的各波 `member_seen`、`half_sent`、`half_seen`、`subtotal_post`、`subtotal_seen`、`final_end`，报告最后结束的核与等待项。发送核借用的观测槽已在 CSV 中拆为独立提交列。不同卡的相对时间不能直接相减。缺少校准或分链路接收时刻时，单列字节和观测边界，不估算端口峰值。
4. 首错先回传失败阶段、两机完整诊断、对应 SHA、命令与已完成的样本。每次尝试单独存档。开发机已离线编译两种算子的干净和打点版本，设备侧 WWN、精度、回放与性能尚待双机验证。
