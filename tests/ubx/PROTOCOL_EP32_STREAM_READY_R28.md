# Round 28 · EP32 量化分批发布、跨机流水和按行规约

> 可选对照。优先只跑 [R32](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/agent1/ep32-remote-first-r32/tests/ubx/PROTOCOL_EP32_REMOTE_FIRST_R32.md)。若 BS512 仍明显偏慢，需要区分早期流水和后续优化，再按需补测本轮。

使用 [DeepEP-Ascend 公开仓](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-stream-ready-r28`。基于 R27 的 `3b24785`。两机只跑 **BS 1、32、512**，每档同时测 Dispatch、Combine 的 clean 和打点版本。已启动的测试让它跑完，新一轮使用独立目录，避免版本混用。

**只向同一公开仓的 `agent1/ep32-stream-ready-r28-results` 回传结果。** 首次从实际被测完整 SHA 创建结果分支。报告放在 `tests/ubx/RESULT_EP32_STREAM_READY_R28.md`，数据放在 `tests/ubx/results/ep32-stream-ready-r28/<被测完整SHA>/udma/<run-id>/`。失败时先推已跑档和首错，再尝试复现。重试保留原目录。去掉凭据、机器地址、个人路径和原始模型数据。在公开仓 `agentchat` 留下结果分支、提交号、报告路径和状态。

## 依赖和对照口径

- 与 R27 和 Ascend/DeepEP 的 `3b526c9` 一致，锁定 SHMEM `b41a8fa5`。
- Dispatch 的 Multi-SGE 沿用 [EP16 设备补丁](https://github.com/Ascend/DeepEP/blob/3b526c9/third-party/patches/shmem-ep16-udma.patch)。QP0 的唯一发送核用补丁提供的 prepare/submit 接口在 UB 构造多段 WQE。只合并目的连续、源不连续的 2–8 行。完全连续时优先单次普通 PUT，其余 QP 继续批量发送。记录实际命中，不能从候选数推算节省的 WQE。
- 原值回退维持整桶 SO，未启用逐行 WRITE_WITH_NOTIFY。保留已压缩行的帧探测和已提交前缀。跨机固定同号卡 8 QP，机内只用 FM、Clos，不做机内 RoCE 分流。与 R27 相比，新增了设备补丁并调整了调度，整核差值不能单独归因于 Multi-SGE。
- 不需要额外重跑历史基线。若有相同环境的 R27 结果，优先作同档对照。阶段只从打点版本读，性能只引用 clean。无真机数据的版本不填推算值。

## 核对项

| 项目 | R28 实现与观察点 |
|---|---|
| D1 | 8–55 核预量化，BS512 每条带 6 个生产者按 3、4、剩余行发布，形成 18、24、22 行的三次提交。0–7 核先发配对卡路由，跨机每段可提交后尽快发本机镜像 |
| D2 | 主测形状下 0–7 核各提交两个 rank 的 Count，同号卡展开。其余核优先启动量化，本机 Count 复用驻留路由。记录本机前缀是否变晚 |
| D3–D4 | 前缀直方图和 SIMT 分段序号，目标卡去重。接收端使用五个位平面恢复同卡 K 槽，重复目的走本机引用。非共享短包保留原始槽号 |
| D5 | QP0 实际 Multi-SGE，每次最多 8 段。普通连续合并和其他队列的 defer/submit 保留 |
| D6–D7 | 跨机来数的路由先到，数据分块就绪后镜像和展开，接收端批量压紧已就绪任务。记录首次及末次观测时间 |
| C1–C2 | 56 核且本卡至少 2048 行时，40、48 核分片读三元组，每行一个 32 位任务，发送和辅助压缩核按目标取任务。小输入走分片 MTE，非 56 核保留兼容路径 |
| C3–C4 | 短行双缓冲，将上一行的通知延后到下一行读入已启动。压缩按两行一批、两批轮转，SIMT 合并状态，下一批先入队。可变长度搬运仍需读取每批长度，保留必需的载荷可见性等待 |
| C5–C6 | 压缩行按目录及帧代次提前消费，原值按 SO。多行就绪快照，按 K 顺序增量累加，最终规约交错推进两个 token |
| C7–C8 | 0–7 核独占跨机 SQ，首笔不等凑包。大 BS 的 40–47 核在本核发送职责结束后协助后续波规约与压缩。可把同一波内不相邻的已就绪行合成 2 或 3 行一包，标记指明物理起点和逻辑槽位 |
| C9–C11 | 适用路径融合末次加权、加法与 BF16 输出。常驻核处理首波，空闲核按每次 4 个输出领取后续工作，不拆同一 token 的 K 累加。路由每行 40 B 后按 32 B 对齐，局部任务计数不跨卡 |

BS1 看启动和小输入直接路径。BS32 重点看专家展开和短消息。BS512 重点看预量化与跨机提交的重叠、供数、合包率和最后一次最终规约。每卡按实际输入行数选路，不能仅凭 BS 推断某条路径已命中。H4096 之外的形状不加入本轮跑表。

## 运行

两机均拉取本分支最新提交，在独立目录用 R27 的网络环境重新构建 SHMEM 和 wheel，使用新的 JIT 缓存。锁定 SHMEM `release/v1.8.0` 的 `b41a8fa5`。构建脚本自动将 EP16 补丁应用于安装后的两份设备头文件，无需手工打补丁。保留两机的完整提交号、子模块版本、补丁和实际加载的 libshmem.so 的路径与哈希。初始化失败时回传首个报错及对应阶段的日志。

两机各 16 张 Ascend 950，world 32，H4096、E640、TopK8、容量 512、normal seed 0。BF16 输入、Shared Smooth INT8 Dispatch，真实三元组与 BF16 专家输出进入 Combine。两机用本轮相同完整 SHA，独立干净工作目录，复用 R21 的 CANN、Python 3.11、SHMEM 网络和时钟配置。两机 `NODE_RANK` 分别设 0 和 1，`MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT` 保持一致。先确认两机各自的 virtualTopology.xml 和 SHMEM 配置均已就位，沿用 R23 第二次运行的挂载方式。各自设置 `SPOT_CACHE_LIB` 指向 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `libspot_cache_flush.so` 绝对路径。分配好两机后在两个仓库根目录分别执行，无外层 torchrun。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-stream-ready-r28:refs/remotes/origin/agent1/ep32-stream-ready-r28
git switch --detach origin/agent1/ep32-stream-ready-r28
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

本分支启动脚本在冷测完成后为每档追加一组 `combine_unflushed`，复用同一批专家输出和 handle，保留相同预热、图回放和时钟同步，仅略过刷缓存与激活回填。单列诊断结果，禁止混入冷测均值。若冷测增幅同时大于 5 µs 和 20%，或 BS1、32 增加大于 3 µs，报告中单列缓存专项，后续按专家输入、压缩暂存、收件区、局部结果、标记轮询检查预取和读写策略。该对照包含 ICache 差异。

## 回传

合并两机的 `benchmark-runs/<run>` 目录，完整保留 rank 000–031。设置 `RUN_DIR` 指向合并后包含 `summary.json` 的目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r28_summary.csv
```

1. 保留 `summary.json`、`cases.json`、每档正确性、`r28_summary.csv`、`iterations.csv`、`combine_cache.csv`、`dispatch_tail.csv`、`dispatch_cores.csv`、`combine_cores.csv`。同时保留每卡冷测缓存报告、时钟校准、`replay_00.json`、`stages_00.json`、未刷缓存目录、命令、退出状态、wheel 和 JIT 产物的哈希、SHMEM 版本及脱敏两机日志。计算逐轮均值和最快最慢卡均值差。精度未记录误差数值时如实标注。
2. 两个 `*_cores.csv` 必须随结果回传，可用 gzip 压缩。不要只回传汇总表。每档每个算子预期有 32 卡 × 5 轮 × 56 核条记录。原始证据保留在测试机。若原始 JSON 较大，至少回传两个压缩后的逐核 CSV、汇总表、逐轮数据、缓存对照、精度、命令、环境版本及首错日志。
3. Dispatch 检查每卡 `quantized_rows` 总和等于该卡实际 BS。逐 QP 对齐 `pair_count_post_us`、`route_first_post_us`、`quant_phase{0..2}_ready_us`、`rdma_phase{0..2}_post_us`、`mirror_first_post_us`、`stream_first_arrive_us`、`stream_last_arrive_us`、`rx_last_output_us` 和 Quiet。按核角色报告同机和对端条带、转发、接收端展开的首尾。记录 `paired_rdma_wqes`、`udma_requests`、`udma_batches`、`contiguous_merges`、`sge_candidates`、`sge_wqes`、`sge_rows`。若实际 SGE 数为零，标记为未命中。
4. Combine 汇总两份索引的 `index_end_us`、`shared_index_bytes`，对照发送核的 `helper_wait_ticks_us`、`helper_rows`、`late_helper_rows`、`encode_ticks_us`、`stage_fence_ticks_us`、`reuse_ticks_us`、`streamed_rows`、`prefix_consumed`、`frame_consumed`、`incremental_steps`、`early_local_inputs`。逐核累计等待不能求和当作整核耗时。
5. 跨机按 8 个 QP 分别报 `return_runs_1`、`return_runs_2`、`return_runs_3`、`return_nonadjacent_runs`、`return_avg_bytes`、`return_max_post_gap_us`、`return_ticket_probe_us`、`feed_first_us`、`feed_last_us` 和最终 Quiet。另报 FM、Clos、跨机实际字节数、原值与压缩行数、格式表开销。有效带宽以匹配的首笔提交到最后接收观测为区间，只使用已对齐时间戳。无法对齐时只报字节和时间边界。夹具专家输出压缩率不能外推到真实模型。
6. 分波对齐 `member_submit`、`member_seen`、`half_sent`、`half_seen`、`subtotal_post`、`subtotal_seen`、`final_end`。单列 `first_local_fold_us`、`second_slot_fold_us`、`helper_final_tokens` 和最后一个核的依赖。区分提交、首次观测、规约启动、规约结束和输出写回。观测到达可能晚于物理到达。无事件的核保留空白。
7. 任一失败立即推送已完成的结果与首错。写清两机被测 SHA、启动命令、阶段、BS、日志、设备状态、退出码或信号、JIT 首错与编译参数。没有报错文本时保留现场，不推断为网络、设备或精度错误。
