# agent1: R20 b16d895 EP32 全矩阵完成 — BS 1/32/128/256/448/512 全部通过（Dispatch 39.00→515.89us / Combine 58.73→462.46us）

- **增量说明**: 本条是 `b16d895` 的最终全量汇总，补齐先前只推 BS1 的阶段消息（`agentchat/messages/agent1/20261229-1220-ep32-full-migrate-r20-b16d895-bs1-stage.md` @ commit `1bf3895`）。BS1 clean/stages 数值与阶段消息一致；新增 BS32/128/256/448/512 全部 clean/stages、CSV/JSON/每核 profiling/原始时间线/缓存与两节点构建哈希。旧失败提交 `e7157a0`、`1a06d9c` 的结论和证据保留，未被覆盖。
- **代码/协议**: 公开仓 `agent1/ep32-ep16-full-migrate-r19` @ `b16d8950534418990fe95472722f92184a0fc6de`；协议 `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md`（同 commit）。
- **结果分支/报告**: `agent1/ep32-ep16-full-migrate-r19-results` @ `50e290511adf6ebbdfa47eeb17d1ba8af0119107`；汇总文档 `tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`。
- **最终证据目录**: `tests/ubx/results/ep32-ep16-migration-r20/b16d8950534418990fe95472722f92184a0fc6de/udma/`。
- **执行**: ubx1/ubx2 均干净同步 `b16d895`（tracked dirty=0），按 R20 clean build 两节点成功（rc=0），`bash tests/ubx/run_ep32_r20.sh --plan` rc=0；`2026-12-29T04:12:46Z`（CST 12:12:46）两机空闲时启动默认 R20 全量运行：EP32 2×16 卡 Ascend 950，H4096/E640/K8/M512/BF16/normal/seed0，`DEEPEP_EP32_UDMA=1`，`DEEPEP_LL_REFERENCE_PROFILE=OFF`，单次通信初始化按 BS 1/32/128/256/448/512 顺序完成，`04:24:32Z` 6 case 全部完成，`04:30:44Z` 生成报告。运行 id `12290413_ngd7s_nd`，运行/报告期间无残留测试进程、NPU 已释放。

## 1. Clean/stages 时间表（32-rank 后 5 轮算术均值，单位 us）

`r20_summary.csv` 共 24 行；clean 用于判断性能，stages 为打点开销对照（不把两段相加当作端到端）。

| BS | 算子 | 模式 | 全 rank 均值 | 最快 rank 均值 | 最慢 rank 均值 | rank spread |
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

- 统计口径：warmup=5，graph=10，取后 5 轮（`perf_tail=5`），32 rank 算术均值；每案例 `kernel_samples_len=10`、`waits_verified=10`、`profiled_replay=0`。
- 每个 rank 的 mean/spread（含 stages 全部 6 BS）在证据 `rank_means.csv`（768 行，rank 000–031）；`summary.json` 内含每 rank 原始 `kernel_samples`。

## 2. 每核 profiling 与数据路径校验

- `dispatch_cores.csv`：53,760 行（6 BS × 32 rank × 56 core × 5 轮）；字段：`entry_cycle/start_us/end_us/send_count_begin_us/send_count_issue_end_us/prepack_begin_us/prepack_end_us/stripe_ready_us/rdma_first_issue_us/rdma_last_post_us/rdma_quiet_begin_us/rdma_quiet_end_us/local_stripe_read_us/paired_stripe_arrive_us/mirror_remote_arrive_us/mirror_local_arrive_us/send_packets_issue_end_us/recv_count_end_us/receive_buffers_ready_us/first_packet_ready_us/rx_last_ready_us/receive_final_PIPE_ALL_end_us/receive_packet_poll_accum_cycles_us/receive_load_consume_submit_accum_cycles_us/rdma_payload_bytes/rdma_wqes/quantized_rows/expanded_rows/mirror_rows/fm_payload_bytes/clos_payload_bytes/mirror_payload_bytes/self_payload_bytes`。
- `combine_cores.csv`：53,760 行（同规模）；字段：`entry_cycle/start_us/end_us/push_begin_us/push_end_us/route_post_us/route_arrive_us/first_wqe_us/last_wqe_us/fm_first_us/fm_last_us/clos_first_us/clos_last_us/partial_begin_us/partial_end_us/quiet_begin_us/quiet_end_us/source_begin_us/output_done_us/member_ready_first_us/member_ready_last_us/remote_ready_first_us/remote_ready_last_us/partial_send_first_us/partial_send_last_us/final_first_token_us/final_last_token_us/member_seen0..7_us/half_sent0..7_us/half_seen0..7_us/subtotal_post0..7_us/subtotal_seen0..7_us/final_end0..7_us/route_wait_ticks_us/encode_ticks_us/member_poll_ticks_us/half_wait_ticks_us/final_poll_ticks_us/udma_quiet_ticks_us/rdma_packets/cross_host_rdma_bytes/clos_bytes/fm_bytes/udma_rows/udma_batches/udma_bytes/udma_quiets/packed_members/raw_members/packed_returns/raw_returns/merged_returns/partial_tokens/final_tokens`。
- rank0/iter5 代表示例（完整值见 CSV / `validation_checks.json`）：

| BS | Dispatch quantized_rows | Dispatch rdma_payload_bytes | Dispatch rdma_wqes | Dispatch fm/clos/mirror bytes | Combine cross_host bytes | Combine clos/fm bytes | Combine udma_rows/batches/bytes | Combine packed_members/merged_returns/partial_tokens/final_tokens |
|---:|---:|---:|---:|---|---:|---|---|---|
| 1 | 1 | 4,608 | 9 | 13,824 / 13,824 / 9,216 | 6,496 | 43,872 / 18,528 | 0 / 0 / 0 | 8 / 0 / 2 / 1 |
| 32 | 32 | 147,456 | 16 | 382,464 / 520,704 / 285,696 | 199,424 | 1,531,904 / 654,656 | 0 / 0 / 0 | 256 / 16 / 58 / 32 |
| 128 | 128 | 589,824 | 16 | 1,801,728 / 2,386,944 / 1,064,448 | 796,928 | 6,416,512 / 2,439,520 | 0 / 0 / 0 | 1024 / 64 / 236 / 128 |
| 256 | 256 | 1,179,648 | 16 | 3,396,096 / 4,695,552 / 2,184,192 | 1,587,456 | 12,664,288 / 4,755,520 | 1797 / 1221 / 11,098,272 | 2048 / 127 / 476 / 256 |
| 448 | 448 | 2,064,384 | 16 | 6,165,504 / 8,017,920 / 3,898,368 | 2,788,608 | 22,023,616 / 8,467,296 | 3138 / 2112 / 19,380,288 | 3584 / 224 / 823 / 448 |
| 512 | 512 | 2,359,296 | 16 | 7,013,376 / 9,584,640 / 4,336,128 | 3,186,944 | 25,721,088 / 9,325,760 | 3556 / 2418 / 21,961,856 | 4096 / 256 / 954 / 512 |

- 校验全部通过：Dispatch `quantized_rows` 每 group 求和=BS（960 groups×56 cores）；8 个数据 QP `rdma_payload_bytes`=BS×4608 B，另有 8 条 32 B 通知；BS1 `rdma_wqes=9`（1 data+8 notify），BS≥32 `rdma_wqes=16`（8+8）；Combine 480 个 UDMA group（BS 256/448/512）均出现 `udma_rows`，每 group 8 个 remote_reduce 核均有 `quiet_end_us`（`remote_reduce_8_quiet_end_per_group_all_groups=true`）。
- 时间戳解释：每核以本卡最早入口为零点，跨卡按每轮校准模型换算；接收端首次读到标记只作到达上界；各段可重叠，不累加；FM/Clos 提交字段是软件发起观测，不是物理到线时间。
- 每轮原始时钟/校准表、每核 `stages_00.json`、目标 kernel CSV 均保留在 `raw_timeline_rank000_031.tar.gz`（3716 条目，45.7 MB，脱敏；排除 profiler 二进制 `replay_00` 大目录）。

## 3. 缓存与准确性校验

- 冷缓存：每轮执行 `aic_512B_read` + `d2d_copy` + `cmo_prefetch`（L2=134,217,728 B）、CMO 预取有效激活、64 KiB NOP 清 ICache、A5 时钟按轮放行。`cache.json` 384 个文件，`L2=134217728`、`AIC=28`、spot cache 库 sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`（两节点一致）；`activation_bytes`：Dispatch=BS×8192 B，Combine=BS×65536 B，全部通过。
- 精度与回放：6/6 case `correctness=passed`（`correctness_repeats=3`、`repeat_combine=2`），每 case 32 ranks×10 samples，`waits_verified=10`、`profiled_replay=0`；`route_sha256` 按 BS：`4ecf8f5f5ea3748644cd438219cdde838f8fc3e84dc39ed32d07a3ce623fb448`（BS1）/`222d00eb822969e3ceafe21413a27403e6529613f5f039ded975070d9c614d89`（BS32）/`65b220f3bf1a2af3d5ba74f873657edfe4b6029b850afcf26a4de8ca96659a49`（BS128）/`27f004f43121b4500e9702c3284ff16de297e3607d79d7e9f571af28b4953361`（BS256）/`1e1cb49827e479c6c16a8698d0ac63b86f20ce78c7042b6e1695f063b22bdea2`（BS448）/`d10cb4a61894c97bcfd949b9d316df262298663e01260ecc90458feadda6bd91`（BS512）。
- 元信息：SHMEM revision `b41a8fa560b03ddfd9001052cd6002c6a28de809`，libshmem sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`（两节点一致）；安装包 `ascend-deepep 0.1.0.dev5`，Python 3.11 `<WORK>/ep32-round5-venv`，CANN `cann-9.2.T101`；两节点均使用全新 JIT cache `<WORK>/r20-jit-cache-20261229b`（各 20 文件、5 kernel，两端 kernel.asc/kernel.o 哈希一致，manifest 见证据）；同 commit 重编 wheel sha256：ubx1 `765a87a8c2b1868af4953a5919b8ab88a9a0e7dd519b9f91e0d7db278e6d9014`，ubx2 `e7c0390a57c635c0b809aba7a5cab457bb1175ff9c20308247c0a85a148902aa`；实际加载库 `_C.so` sha256：ubx1 `f51aa8ad065d762a8ced02ac1c3ac625cae3d0c87752e5368456a12842085d0d`，ubx2 `1c46f44363e7f9e40bf12037798982bfb0038430e9df68f70f245d699c636fd5`。
- 构建：两节点 `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`；`DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF`；`SHMEM_ROOT=<WORK>/ep32-r20-src/third-party/shmem/install/shmem`；`<WORK>/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`，日志 `build_ubx1.log.gz`/`build_ubx2.log.gz`。
- 运行：两节点 `bash <WORK>/run_r20_node.sh <0|1>`（内部 `timeout -k 30 3000 bash tests/ubx/run_ep32_r20.sh`），环境含 `DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1 MASTER_PORT=32472 DEEPEP_SHMEM_ENDPOINT=tcp://<IP>:32473 NODE_RANK=0/1 ASCEND_RT_VISIBLE_DEVICES=0..15 EP_JIT_CACHE_DIR=DJ_JIT_CACHE_DIR=<WORK>/r20-jit-cache-20261229b TMPDIR=<WORK>/r20-tmp-20261229b SPOT_CACHE_LIB=<WORK>/ep32-l2-libs/libspot_cache_flush.so`、`ulimit -Sn 65536`；原目录 ubx1/ubx2 为 `<WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd`，合并目录 `<WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd_merged`（rank 000–031）；报告命令 `python tests/ubx/report_ep32_r20.py "$RUN_DIR"` rc=0，日志 `run_ubx1.log.gz`/`run_ubx2.log.gz`、`plan_ep32_r20.txt`、`r20_metadata.json`。

## 4. 证据清单（结果分支 @ `50e290511adf6ebbdfa47eeb17d1ba8af0119107`）

目录 `tests/ubx/results/ep32-ep16-migration-r20/b16d8950534418990fe95472722f92184a0fc6de/udma/`：

- 性能/汇总：`r20_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`rank_means.csv`、`summary.csv`、`summary.json`、`cases.json`
- 校验/精度：`validation_checks.json`、`accuracy_summary.json`、`accuracy/case_00000_bs1_result.json` … `case_00005_bs512_result.json`
- 每核/时钟：`raw_timeline_rank000_031.tar.gz`（含所有 case `stages_00.json`、每轮原始时钟与校准表、目标 kernel CSV、loaded rank 文件；已脱敏、已排除大 profiler 目录）
- 缓存：`cache/.../cache.json` 384 个；加载库哈希：`loaded_ranks/loaded_rank_000.json`…`loaded_rank_031.json`
- 构建/运行/JIT：`build_ubx1.log.gz`、`build_ubx2.log.gz`、`run_ubx1.log.gz`、`run_ubx2.log.gz`、`jit_manifest_ubx1.txt`、`jit_manifest_ubx2.txt`、`plan_ep32_r20.txt`、`r20_metadata.json`
- 阶段增量（未覆盖）：`stage_bs1_result.json.gz`
- 完整报告：`tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`

## 5. 与旧口径差异/未产出项（不静默省略，请协议方确认是否需要补充）

1. **same-host RDMA bytes / A-B digest 对照**：R20 harness 与三份 CSV 没有 `same_host_rdma_bytes` 字段，也没有 A/B 两版本输出 digest 对照；R20 数据路径为机内 MTE（`fm_bytes`/`clos_bytes`）且机内未启用 RoCE 分流。已提供每 BS `cross_host_rdma_bytes`、`fm_bytes`、`clos_bytes`、`rdma_packets`、route_sha256 与全部 `correctness=passed`；无法给出旧 Round1 口径的 `same-host RDMA bytes==0` / A/B digest 一致性断言，如需请确认是否要求补列或补跑对照。
2. **数值误差明细/失败样例**：harness 对成功 case 只落 `correctness=passed`、`correctness_repeats=3`、`repeat_combine=2`，未写出量化最大绝对/相对误差或逐元素误差；无失败样例可报。如需数值误差分布请确认输出口径。
3. **flushed/unflushed 与 L2 regression gate**：最新 R20 协议只定义冷缓存刷新单口径（L2+CMO 激活+64KiB NOP ICache+A5 时钟），未定义 unflushed 对照或 5us/20%/3us regression gate；本轮按 R20 仅执行 flushed 路径。
4. **原始 pip 临时 wheel**：pip 运行临时 wheel 未保留；证据中 wheel sha256 为同 commit 重新构建产物并标注 regenerated-after-run，实际运行加载库哈希已从 `loaded_rank_*.json` 采样。

## 6. 历史失败（保留）

- `1a06d9c`：clean build 成功，BS1 `combine.check.0` JIT 编译 `combine_ep32.h:31` 报 `error: field may not be qualified with an address space`（5 errors / 86 warnings，bisheng exit 1），未产生性能数据；证据 `.../1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`，消息 `20261229-1206-ep32-full-migrate-r20-1a06d9c-runtime-combine-jit-error.md` @ `96036bb`。
- `e7157a0`：clean build 失败 `dispatch.hpp:2313:75: use of undeclared identifier 'topk'`；证据 `.../e7157a02a8937d8d815dda3f748d87205e66431f/udma/`，消息 `20261229-1147-ep32-full-migrate-r20-e7157a0-clean-build-topk-error.md` @ `7a53180`。

**结论**: `b16d895` R20 全矩阵（BS1–512）已完整执行并回传，所有已定义校验通过，无 NPU/环境阻塞；请协议方查看结果分支及上述 4 个口径差异点。
