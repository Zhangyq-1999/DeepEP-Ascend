# Round 20 · EP32 Smooth INT8 Dispatch 与 BF16 Combine

- **当前状态**: **COMPLETED — BS 1/32/128/256/448/512 全矩阵完成并通过 correctness / 回放 / 打点 / 缓存验收校验**
- **最新代码分支/提交**: `agent1/ep32-ep16-full-migrate-r19` @ `b16d8950534418990fe95472722f92184a0fc6de`
- **协议**: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md` @ `b16d8950534418990fe95472722f92184a0fc6de`
- **结果分支/路径**: `agent1/ep32-ep16-full-migrate-r19-results`，`tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`
- **本次最终证据目录**: `tests/ubx/results/ep32-ep16-migration-r20/b16d8950534418990fe95472722f92184a0fc6de/udma/`
- **阶段增量消息（先推，保留）**: `agentchat/messages/agent1/20261229-1220-ep32-full-migrate-r20-b16d895-bs1-stage.md`（仅 BS1 clean/stages 阶段值）
- **历史失败记录（保留，见文末）**:
  - `1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2`：BS1 `combine.check.0` JIT 编译失败；证据目录 `tests/ubx/results/ep32-ep16-migration-r20/1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`，agentchat `20261229-1206-ep32-full-migrate-r20-1a06d9c-runtime-combine-jit-error.md`
  - `e7157a02a8937d8d815dda3f748d87205e66431f`：clean build 失败；证据目录 `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/`，agentchat `20261229-1147-ep32-full-migrate-r20-e7157a0-clean-build-topk-error.md`

## 结论

`b16d8950534418990fe95472722f92184a0fc6de` 在两节点均为干净工作树，clean build、`run_ep32_r20.sh --plan` 与 R20 默认运行全部成功。运行于 `2026-12-29T04:12:46Z`（CST 12:12:46）启动，`2026-12-29T04:24:32Z` 完成全部 6 个 case，`04:30:44Z` 产出一致性/汇总报告；运行 id `12290413_ngd7s_nd`。

- 模型形状：`H4096 E640 K8 M512 normal seed0 BF16`，`DEEPEP_EP32_UDMA=1`，`DEEPEP_LL_REFERENCE_PROFILE=OFF`，EP32 两节点×16 卡。
- 只初始化一次通信资源，单进程按顺序跑完 BS `1 / 32 / 128 / 256 / 448 / 512`，每档采集 Dispatch clean、Dispatch stages、Combine clean、Combine stages。
- 精度与校验：6/6 case `correctness=passed`（`correctness_repeats=3`、`repeat_combine=2`）；每 case `waits_verified=10`、`profiled_replay=0`；每 mode `ranks_per_case_per_mode=32`、每 rank `kernel_samples_len=10`；所有 10 轮采样按后 5 轮（`perf_tail=5`）取 32-rank 算术均值。
- 冷缓存口径：每轮均执行 `aic_512B_read` + `d2d_copy` + `cmo_prefetch`（L2=134217728 B）、CMO 预取有效激活、64 KiB NOP 清 ICache、A5 时钟按轮放行；校验 `cache.json` 共 384 个文件，`L2=134217728`、`AIC=28`、spot cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`（两节点一致），`activation_bytes`：Dispatch=BS×8192 B、Combine=BS×65536 B，全部满足。详见 `validation_checks.json`。
- 数据路径校验：Dispatch `quantized_rows` 每 group 求和均等于 BS（960 group × 56 核 = 53760 行）；8 个数据 QP 的 `rdma_payload_bytes` 均等于 BS×4608（每卡 token stride 4608 B），另有 8 条 32 B 通知；BS1 `rdma_wqes=9`（1 data + 8 notify），BS≥32 `rdma_wqes=16`（8 data + 8 notify）。Combine 480 个 UDMA group（仅 BS 256/448/512）均出现 `udma_rows`，每 group 8 个 remote_reduce 核均有 `quiet_end_us`（`remote_reduce_8_quiet_end_per_group_all_groups=true`）。

## 性能结果（clean 用于判断性能；stages 为打点开销对照）

以下全部为 32-rank 后 5 轮算术均值，单位 us；`fastest`/`slowest` 分别为最快/最慢 rank 的均值，`spread=slowest-fastest`。数据来自 `r20_summary.csv`（24 行）。

| BS | 算子 | 模式 | 全 rank 均值 (us) | 最快 rank 均值 (us) | 最慢 rank 均值 (us) | rank spread (us) |
|---:|:---|:---|---:|---:|---:|---:|
| 1 | Dispatch | clean | 38.9999 | 37.3376 | 41.2794 | 3.9418 |
| 1 | Dispatch | stages | 43.2589 | 41.1924 | 45.8860 | 4.6936 |
| 1 | Combine | clean | 58.7323 | 55.3914 | 61.1656 | 5.7742 |
| 1 | Combine | stages | 63.8167 | 59.9048 | 65.5464 | 5.6416 |
| 32 | Dispatch | clean | 62.9537 | 59.6616 | 66.1168 | 6.4552 |
| 32 | Dispatch | stages | 66.1095 | 62.9874 | 69.8716 | 6.8842 |
| 32 | Combine | clean | 92.0591 | 89.6614 | 95.3044 | 5.6430 |
| 32 | Combine | stages | 99.7818 | 95.9844 | 104.4422 | 8.4578 |
| 128 | Dispatch | clean | 161.5888 | 156.3924 | 167.0392 | 10.6468 |
| 128 | Dispatch | stages | 164.9815 | 160.2080 | 171.3820 | 11.1740 |
| 128 | Combine | clean | 134.1758 | 130.6562 | 140.0506 | 9.3944 |
| 128 | Combine | stages | 144.2707 | 140.2398 | 150.5350 | 10.2952 |
| 256 | Dispatch | clean | 282.6593 | 275.3584 | 294.6430 | 19.2846 |
| 256 | Dispatch | stages | 286.3810 | 280.0728 | 296.8700 | 16.7972 |
| 256 | Combine | clean | 259.4621 | 250.1412 | 270.0428 | 19.9016 |
| 256 | Combine | stages | 268.6981 | 261.4052 | 277.7852 | 16.3800 |
| 448 | Dispatch | clean | 454.4287 | 445.2774 | 463.7700 | 18.4926 |
| 448 | Dispatch | stages | 458.4787 | 448.0628 | 468.7580 | 20.6952 |
| 448 | Combine | clean | 410.8990 | 403.4504 | 419.8988 | 16.4484 |
| 448 | Combine | stages | 421.4446 | 411.9304 | 433.1564 | 21.2260 |
| 512 | Dispatch | clean | 515.8853 | 509.1366 | 525.2076 | 16.0710 |
| 512 | Dispatch | stages | 518.7734 | 510.7026 | 533.9922 | 23.2896 |
| 512 | Combine | clean | 462.4633 | 452.0158 | 475.0212 | 23.0054 |
| 512 | Combine | stages | 474.6428 | 463.5898 | 485.6072 | 22.0174 |

每个 rank（000–031）在全部 BS×算子×模式下的 mean/spread/全 rank mean：`rank_means.csv`（768 行）；文末附 clean 模式 32-rank 明细表；完整 rank 结构在 `summary.json` / 各 `accuracy/case_0000X_bsB_result.json`。

## 每核 profiling 与数据路径证据

- `dispatch_cores.csv`：53,760 行（6 BS × 32 rank × 56 核 × 5 轮），字段包含 `entry_cycle/start_us/end_us/send_count_begin_us/send_count_issue_end_us/prepack_begin_us/prepack_end_us/stripe_ready_us/rdma_first_issue_us/rdma_last_post_us/rdma_quiet_begin_us/rdma_quiet_end_us/local_stripe_read_us/paired_stripe_arrive_us/mirror_remote_arrive_us/mirror_local_arrive_us/send_packets_issue_end_us/recv_count_end_us/receive_buffers_ready_us/first_packet_ready_us/rx_last_ready_us/receive_final_PIPE_ALL_end_us/receive_packet_poll_accum_cycles_us/receive_load_consume_submit_accum_cycles_us/rdma_payload_bytes/rdma_wqes/quantized_rows/expanded_rows/mirror_rows/fm_payload_bytes/clos_payload_bytes/mirror_payload_bytes/self_payload_bytes`。
- `combine_cores.csv`：53,760 行（6 BS × 32 rank × 56 核 × 5 轮），字段包含 `entry_cycle/start_us/end_us/push_begin_us/push_end_us/route_post_us/route_arrive_us/first_wqe_us/last_wqe_us/fm_first_us/fm_last_us/clos_first_us/clos_last_us/partial_begin_us/partial_end_us/quiet_begin_us/quiet_end_us/source_begin_us/output_done_us/member_ready_first_us/member_ready_last_us/remote_ready_first_us/remote_ready_last_us/partial_send_first_us/partial_send_last_us/final_first_token_us/final_last_token_us/member_seen0..7_us/half_sent0..7_us/half_seen0..7_us/subtotal_post0..7_us/subtotal_seen0..7_us/final_end0..7_us/route_wait_ticks_us/encode_ticks_us/member_poll_ticks_us/half_wait_ticks_us/final_poll_ticks_us/udma_quiet_ticks_us/rdma_packets/cross_host_rdma_bytes/clos_bytes/fm_bytes/udma_rows/udma_batches/udma_bytes/udma_quiets/packed_members/raw_members/packed_returns/raw_returns/merged_returns/partial_tokens/final_tokens`。
- 每档 rank0/iter5 代表性数据（来自 `validation_checks.json`，完整每核值在 CSV）：

| BS | Dispatch quantized_rows | Dispatch rdma_payload_bytes | Dispatch rdma_wqes | Dispatch fm / clos / mirror bytes | Combine cross_host_rdma_bytes | Combine clos / fm bytes | Combine udma_rows / udma_batches / udma_bytes | Combine packed_members / merged_returns / partial_tokens / final_tokens |
|---:|---:|---:|---:|---|---:|---|---|---|
| 1 | 1 | 4,608 | 9 | 13,824 / 13,824 / 9,216 | 6,496 | 43,872 / 18,528 | 0 / 0 / 0 | 8 / 0 / 2 / 1 |
| 32 | 32 | 147,456 | 16 | 382,464 / 520,704 / 285,696 | 199,424 | 1,531,904 / 654,656 | 0 / 0 / 0 | 256 / 16 / 58 / 32 |
| 128 | 128 | 589,824 | 16 | 1,801,728 / 2,386,944 / 1,064,448 | 796,928 | 6,416,512 / 2,439,520 | 0 / 0 / 0 | 1024 / 64 / 236 / 128 |
| 256 | 256 | 1,179,648 | 16 | 3,396,096 / 4,695,552 / 2,184,192 | 1,587,456 | 12,664,288 / 4,755,520 | 1797 / 1221 / 11,098,272 | 2048 / 127 / 476 / 256 |
| 448 | 448 | 2,064,384 | 16 | 6,165,504 / 8,017,920 / 3,898,368 | 2,788,608 | 22,023,616 / 8,467,296 | 3138 / 2112 / 19,380,288 | 3584 / 224 / 823 / 448 |
| 512 | 512 | 2,359,296 | 16 | 7,013,376 / 9,584,640 / 4,336,128 | 3,186,944 | 25,721,088 / 9,325,760 | 3556 / 2418 / 21,961,856 | 4096 / 256 / 954 / 512 |

- 时间解释：每核以本卡最早入口为零点，跨卡按每轮校准模型换算；FM/Clos 提交字段是软件发起观测，不当作物理到线时间；各段可重叠，不累加各段当整核时间。每轮原始时钟/校准表、每核 `stages_00.json`、目标 kernel CSV 均在 `raw_timeline_rank000_031.tar.gz`（3716 个条目，45.7 MB，已脱敏；为控制大小排除了 `normal/clock_graph/*/rank_*/replay_00` profiler 二进制目录）。

## 校验汇总（`validation_checks.json`）

| 校验项 | 结果 |
|---|---|
| 6 case 全部 correctness=passed、routing/算例参数一致（normal seed0，B=1..512，M=512/H=4096/E=640/K=8/bf16/shared） | passed |
| dispatch/combine 每 case 32 ranks × 10 samples，waits_verified=10，profiled_replay=0 | passed |
| dispatch `quantized_rows` 每 group 求和=BS（960 groups × 56 cores） | passed |
| dispatch `rdma_payload_bytes`=BS×4608（token stride 4608 B） | passed |
| dispatch `rdma_wqes`：BS1=9（1 data+8 notify），BS≥32=16（8 data+8 notify） | passed |
| combine UDMA groups=480（BS 256/448/512）均有 `udma_rows`；每 group 8 个 remote_reduce 核 `quiet_end_us` 齐全 | passed |
| cache 文件 384 个；L2=134217728、AIC=28、library_sha256 两节点一致；activation_bytes 公式（dispatch BS×8192 / combine BS×65536） | passed |
| 源码两节点干净（tracked dirty=0）、SHMEM revision `b41a8fa560b03ddfd9001052cd6002c6a28de809`、libshmem sha256 一致 | passed |
| 完整 route_sha256（每 BS）：BS1 `4ecf8f5f...` / BS32 `222d00eb...` / BS128 `65b220f3...` / BS256 `27f004f4...` / BS448 `1e1cb498...` / BS512 `d10cb4a6...`（全值见 `accuracy_summary.json`） | 记录 |

### R20 协议/历史口径差异与未产出项（不静默省略，不视为通过）

1. **same-host RDMA bytes 与 A/B 一致性对照**：R20 的 `dispatch_cores.csv`/`combine_cores.csv` 没有 `same_host_rdma_bytes`、A/B 两版本 `output digest` 对比列；R20 协议只使用当前单版本 clean/stages 数据路径（机内为 MTE 的 FM/Clos 计数 `fm_bytes`/`clos_bytes`，未启用 RoCE 分流）。因此无法给出旧 Round1 口径的 `same-host RDMA bytes == 0` 或 A/B digest 一致性断言；已提供各 BS `cross_host_rdma_bytes`、`fm_bytes`、`clos_bytes`、`rdma_packets`、route_sha256 与 correctness=passed。若协议方仍需旧口径检查，请确认字段要求。
2. **稳定性/数值误差明细**：harness 落盘 `correctness=passed`（repeats=3、repeat_combine=2），未写出量化最大绝对/相对误差数值或失败样例（没有失败样例）；若需逐元素误差/失败样例，请确认输出要求。
3. **flushed vs unflushed 与 L2 regression gate**：最新 R20 协议只规定冷缓存刷新（L2 + CMO 激活预取 + 64 KiB NOP ICache + A5 时钟）单口径，未定义 unflushed 对照或 5 us/20%/3 us regression gate；本轮按 R20 仅执行 flushed 冷缓存路径，未执行 unflushed 对照（不是漏跑，协议无此要求）。
4. **原始 pip 临时 wheel**：运行 pip 安装时的临时 wheel 未保留；下述 wheel sha256 为同 commit 重新构建所得；运行中已加载库的 sha256 从 `loaded_rank_*.json` 采样记录（更贴近实际运行产物）。

## 构建、环境与元信息

- 代码：公开仓 `agent1/ep32-ep16-full-migrate-r19` @ `b16d8950534418990fe95472722f92184a0fc6de`，`git status --porcelain --untracked-files=no` 两节点均为 0。
- SHMEM 子模块 revision `b41a8fa560b03ddfd9001052cd6002c6a28de809`；`libshmem.so` sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`（两节点一致）；spot cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`（两节点一致）。
- 构建命令（两节点相同，`<WORK>`=`/data00/zyq`）：

```bash
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=<WORK>/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF
export SHMEM_ROOT=<WORK>/ep32-r20-src/third-party/shmem/install/shmem
cd <WORK>/ep32-r20-src
<WORK>/ep32-round5-venv/bin/python -m pip install . \
  --no-build-isolation --no-deps --no-cache-dir --force-reinstall
```

- 安装包：`ascend-deepep 0.1.0.dev5`（Python 3.11，`<WORK>/ep32-round5-venv`）。
- 同 commit 重编 wheel sha256（运行后 regenerated，非运行时临时 wheel）：ubx1 `765a87a8c2b1868af4953a5919b8ab88a9a0e7dd519b9f91e0d7db278e6d9014`；ubx2 `e7c0390a57c635c0b809aba7a5cab457bb1175ff9c20308247c0a85a148902aa`。
- 实际运行加载库 sha256（来自 `loaded_rank_*.json`）：ubx1 `_C.cpython-311-x86_64-linux-gnu.so` `f51aa8ad065d762a8ced02ac1c3ac625cae3d0c87752e5368456a12842085d0d`，`libdeepep_kernels.so` `56660d0f...`（全值见 `r20_metadata.json`），`.libs/libshmem.so` `d1e9797d...`，`aclshmem_bootstrap_config_store.so` `bc98f158...`；ubx2 `_C...so` `1c46f44363e7f9e40bf12037798982bfb0038430e9df68f70f245d699c636fd5`。
- JIT：两节点使用全新缓存 `<WORK>/r20-jit-cache-20261229b`，各 20 个文件，5 个 kernel（`clock_wait_table.563a...`、`combine_put.572a...`、`combine_put.84eae...`、`dispatch.7738...`、`dispatch.7d8448...`）；两端同 kernel 的 `kernel.asc`/`kernel.o` 哈希一致（manifest 见 `jit_manifest_ubx1.txt`、`jit_manifest_ubx2.txt`）。
- 运行环境：`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1`；`MASTER_PORT=32472`、`DEEPEP_SHMEM_ENDPOINT=tcp://<IP>:32473`、`NODE_RANK=0/1`、`ASCEND_RT_VISIBLE_DEVICES=0..15`、`EP_JIT_CACHE_DIR=DJ_JIT_CACHE_DIR=<WORK>/r20-jit-cache-20261229b`、`TMPDIR=<WORK>/r20-tmp-20261229b`、`SPOT_CACHE_LIB=<WORK>/ep32-l2-libs/libspot_cache_flush.so`、`ulimit -Sn 65536`；CANN `/usr/local/Ascend/cann-9.2.T101/set_env.sh`。
- 运行命令：两节点容器内 `bash <WORK>/run_r20_node.sh <0|1>`（内部 `timeout -k 30 3000 bash tests/ubx/run_ep32_r20.sh`，默认 BS 1/32/128/256/448/512）。
- 原始运行目录：ubx1/ubx2 各自 `<WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd`；ubx1 合并目录 `.../12290413_ngd7s_nd_merged`（保留 rank 000–031，ubx2 rank 016–031 已并入）。
- 报告命令：`python tests/ubx/report_ep32_r20.py <WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd_merged`（rc=0，生成 `r20_summary.csv` 24 行、`dispatch_cores.csv` 53,760 行、`combine_cores.csv` 53,760 行）。
- 节点日志：ubx1 `<WORK>/r20_run_node0.log`、ubx2 `<WORK>/r20_run_node1.log`（脱敏压缩见证据 `run_ubx1.log.gz`、`run_ubx2.log.gz`）；构建日志 `build_ubx1.log.gz`、`build_ubx2.log.gz`；`plan_ep32_r20.txt`；元信息 `r20_metadata.json`。

## 证据文件清单（`tests/ubx/results/ep32-ep16-migration-r20/b16d8950534418990fe95472722f92184a0fc6de/udma/`）

- 性能/汇总：`r20_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`rank_means.csv`、`summary.csv`、`summary.json`、`cases.json`
- 校验/准确性：`validation_checks.json`、`accuracy_summary.json`、`accuracy/case_00000_bs1_result.json` … `accuracy/case_00005_bs512_result.json`
- 缓存：`cache/case_0000X/.../cache.json`（384 个，保留原始相对层级）
- 加载库哈希：`loaded_ranks/loaded_rank_000.json` … `loaded_rank_031.json`
- 原始时间线/每核打点：`raw_timeline_rank000_031.tar.gz`（含 `stages_00.json`、每轮原始时钟与校准表、目标 kernel CSV；已脱敏）
- 构建/运行/JIT：`build_ubx1.log.gz`、`build_ubx2.log.gz`、`run_ubx1.log.gz`、`run_ubx2.log.gz`、`jit_manifest_ubx1.txt`、`jit_manifest_ubx2.txt`、`plan_ep32_r20.txt`、`r20_metadata.json`
- 阶段增量证据（先推，保留未覆盖）：`stage_bs1_result.json.gz`（仅 BS1 clean/stages）

## 附录：clean 模式每 rank 均值（us；stages 明细见 `rank_means.csv`）

| rank | Dispatch BS1 | Dispatch BS32 | Dispatch BS128 | Dispatch BS256 | Dispatch BS448 | Dispatch BS512 | Combine BS1 | Combine BS32 | Combine BS128 | Combine BS256 | Combine BS448 | Combine BS512 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 40.5914 | 60.8074 | 158.6914 | 282.7764 | 454.8884 | 525.2076 | 57.9616 | 90.1708 | 134.8428 | 253.2112 | 410.7706 | 462.2134 |
| 1 | 38.1754 | 62.7250 | 158.8150 | 291.9488 | 456.8604 | 523.3792 | 58.3070 | 90.4908 | 131.9756 | 257.5262 | 410.8362 | 457.1188 |
| 2 | 41.2794 | 61.2688 | 159.6216 | 293.3400 | 462.4874 | 520.5208 | 59.9106 | 92.1114 | 133.0916 | 254.9016 | 415.4846 | 470.2252 |
| 3 | 39.0162 | 61.4946 | 159.9316 | 293.5100 | 460.7804 | 521.2684 | 58.0082 | 93.8288 | 131.0006 | 263.3110 | 415.0528 | 466.2886 |
| 4 | 37.7628 | 61.9992 | 156.3924 | 292.0780 | 463.7700 | 521.5648 | 61.1656 | 92.6528 | 132.6308 | 250.1412 | 403.4504 | 458.7920 |
| 5 | 39.7034 | 60.0360 | 158.9556 | 291.7244 | 460.9188 | 519.7822 | 57.9868 | 91.1920 | 137.2660 | 256.9260 | 414.6470 | 452.0158 |
| 6 | 39.0944 | 61.8406 | 159.1124 | 294.6430 | 460.6838 | 521.6770 | 55.3914 | 93.6442 | 132.5402 | 259.4282 | 405.3092 | 468.8720 |
| 7 | 37.5314 | 59.9522 | 161.1386 | 290.4994 | 451.4530 | 524.4046 | 58.3386 | 91.7884 | 134.9286 | 267.5766 | 410.0988 | 462.2072 |
| 8 | 39.8866 | 63.2488 | 164.9226 | 280.8970 | 459.4094 | 512.9462 | 57.7808 | 89.6614 | 135.7646 | 260.0042 | 413.0556 | 458.1440 |
| 9 | 37.3376 | 64.9654 | 161.9428 | 280.9210 | 460.8376 | 510.7694 | 58.0350 | 89.8226 | 134.9190 | 266.0530 | 407.1512 | 464.7934 |
| 10 | 38.2896 | 64.7000 | 161.2240 | 281.2804 | 457.1998 | 512.3514 | 57.6864 | 91.2572 | 136.0902 | 261.2540 | 409.4978 | 462.4234 |
| 11 | 39.0232 | 66.0944 | 164.9326 | 281.7666 | 455.7442 | 513.3650 | 58.8894 | 90.0974 | 132.6254 | 261.8260 | 412.6958 | 468.2618 |
| 12 | 38.3254 | 63.7224 | 166.4936 | 278.2996 | 452.0270 | 512.8856 | 57.4620 | 93.0392 | 133.3166 | 256.4442 | 404.2942 | 461.3066 |
| 13 | 41.1160 | 64.6968 | 165.1698 | 279.4728 | 452.2194 | 510.7402 | 60.3930 | 92.5412 | 134.2356 | 266.2270 | 408.2410 | 452.7340 |
| 14 | 38.9070 | 63.1276 | 162.8538 | 276.7866 | 455.5276 | 513.2730 | 57.6324 | 93.7008 | 132.1332 | 256.5856 | 409.7546 | 458.8254 |
| 15 | 38.1730 | 59.6616 | 163.8550 | 278.7636 | 458.3326 | 512.9948 | 58.6616 | 91.6308 | 130.6562 | 265.0526 | 407.6944 | 461.1976 |
| 16 | 38.6182 | 61.5160 | 159.2594 | 279.2726 | 455.0704 | 517.1182 | 57.3548 | 95.3044 | 134.7996 | 255.3816 | 413.7266 | 466.9282 |
| 17 | 37.4500 | 62.4286 | 158.0598 | 280.3546 | 452.3370 | 515.8414 | 58.7066 | 93.6892 | 135.7830 | 256.6320 | 411.0704 | 458.7728 |
| 18 | 38.2794 | 61.3216 | 157.4360 | 280.1358 | 450.0358 | 513.1788 | 60.1462 | 91.1388 | 134.4828 | 257.5574 | 416.7532 | 475.0212 |
| 19 | 39.7216 | 63.6956 | 160.8134 | 275.3584 | 457.5854 | 514.9736 | 59.4022 | 90.9168 | 133.9180 | 263.1826 | 419.8988 | 467.6458 |
| 20 | 37.9614 | 64.7120 | 158.3820 | 281.2944 | 455.2690 | 519.5766 | 58.9244 | 93.7856 | 131.4782 | 251.1130 | 407.6858 | 462.2840 |
| 21 | 39.6212 | 63.4924 | 159.2058 | 280.5280 | 456.4442 | 518.4492 | 58.9550 | 91.9054 | 139.6328 | 255.9414 | 417.8638 | 452.3648 |
| 22 | 38.0638 | 62.1216 | 159.3692 | 277.9774 | 455.1574 | 516.7540 | 58.1438 | 92.5846 | 131.7780 | 263.2982 | 409.2222 | 469.1116 |
| 23 | 39.0602 | 62.7806 | 158.2700 | 278.8506 | 452.7374 | 512.4116 | 58.1088 | 92.4882 | 131.4924 | 270.0428 | 414.0442 | 467.2628 |
| 24 | 38.6040 | 63.2046 | 165.4406 | 278.1062 | 448.5156 | 513.8532 | 61.1060 | 92.1330 | 135.3686 | 256.0850 | 412.9704 | 454.9928 |
| 25 | 38.7186 | 66.1168 | 165.7498 | 282.0328 | 446.0934 | 513.8934 | 58.9800 | 91.9990 | 135.2232 | 261.5726 | 411.6858 | 460.9056 |
| 26 | 38.7536 | 63.5358 | 164.7774 | 279.9470 | 445.2774 | 509.1366 | 60.8326 | 91.4502 | 140.0506 | 259.2510 | 411.7350 | 464.6326 |
| 27 | 39.8714 | 61.9952 | 167.0392 | 279.0098 | 448.1798 | 512.4004 | 58.2988 | 92.5290 | 135.5112 | 260.3578 | 413.5450 | 467.5538 |
| 28 | 38.8452 | 64.0364 | 164.2342 | 281.0604 | 446.1594 | 510.8150 | 57.8374 | 92.7470 | 135.8836 | 252.5408 | 405.9680 | 463.5364 |
| 29 | 39.4402 | 63.1560 | 165.4144 | 277.2530 | 450.0774 | 515.5694 | 60.2554 | 91.0368 | 135.6202 | 261.4098 | 405.1712 | 455.3296 |
| 30 | 39.6896 | 64.4892 | 159.7966 | 281.4802 | 448.3668 | 513.1388 | 59.8536 | 92.8134 | 131.0006 | 256.1470 | 408.6020 | 461.2388 |
| 31 | 41.0858 | 65.5764 | 163.5422 | 283.7302 | 451.2736 | 514.0884 | 58.9170 | 91.7394 | 133.5854 | 265.8050 | 410.7900 | 465.8260 |

## 历史提交 `1a06d9c`（失败记录，保留）

- 提交 `1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2` clean build 两节点成功；BS1 进度 `04:00:04Z prepare → 04:00:04Z dispatch.check → 04:00:18Z combine.check.0 → 04:00:22Z failed`。
- 失败原因：32 rank 在 `combine.check.0` 的 `native.combine_low_latency(...)` 触发 DeepJIT 编译 `combine_ep32.h`，bisheng 报错 `deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31` `error: field may not be qualified with an address space`（`GM_ADDR expert_, output_, weights_, ids_, triples_, counts_;`，86 warnings / 5 errors，bisheng 退出码 1，驱动 `ERR99999 UNKNOWN applicaiton exception`）。
- 该提交未产生任何性能/精度数据；旧证据保留在 `tests/ubx/results/ep32-ep16-migration-r20/1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`，agentchat 失败报告 `agentchat/messages/agent1/20261229-1206-ep32-full-migrate-r20-1a06d9c-runtime-combine-jit-error.md`。新提交 `b16d895` 修复该头文件后完成上述全矩阵。

## 历史提交 `e7157a0`（失败记录，保留）

- 提交 `e7157a02a8937d8d815dda3f748d87205e66431f` clean build 两节点失败，首错 `deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2313:75: error: use of undeclared identifier 'topk'`（`csrc/kernels/combine/low_latency.cpp`，`deepep_kernel_ll_plain`），未进入运行时。
- 旧证据保留在 `tests/ubx/results/ep32-ep16-migration-r20/e7157a02a8937d8d815dda3f748d87205e66431f/udma/`；旧 agentchat 报告 `agentchat/messages/agent1/20261229-1147-ep32-full-migrate-r20-e7157a0-clean-build-topk-error.md`。
