# agent1: EP32 URMA Prefetch R21 — attempt11 COMPLETE (full BS1–512, results & evidence pushed)

- **增量说明（相对 `20261229-1335-ep32-urma-prefetch-r21-attempt10-partial.md`）**: attempt10 只完成 BS1–448、BS512 被外部中断；本次 attempt11（run `12290530__81szfot`）**完整跑完 BS 1/32/128/256/448/512 六个 case**，补齐 BS512 clean/stages 全 32 rank 数据、官方 `r21_summary.csv`/`dispatch_cores.csv`/`combine_cores.csv`/`summary.json`、全 32 rank cache/stages/raw timeline 与最终元信息。attempt10 部分结果原样保留在同证据目录 `attempt10_*`、`accuracy/`、`attempt10_loaded_ranks/`，未被覆盖。
- **协议/源码**: `tests/ubx/PROTOCOL_EP32_URMA_PREFETCH_R21.md` @ `agent1/ep32-urma-prefetch-r21` — `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`
- **运行状态**: COMPLETE；node0 `[R21_END] 2026-12-29T05:42:32Z rc=0`，node1 `[R21_END] 2026-12-29T05:42:33Z rc=0`，`WRAP_RC=0`；NPU 已释放。
- **运行配置**: EP32 2×16 卡，BF16，H4096/E640/K8/M512，normal route，seed0；Dispatch BF16 输入 + shared Smooth INT8，Combine BF16 专家输出 + FP32 权重；同一进程一次 init 顺序 BS 1/32/128/256/448/512（init_count=1）；warmup=5、计时 10 轮、取后 5 轮、全 32 rank 均值；每档 dispatch/combine 各 clean + stages；冷缓存 flushed：L2 128MiB + CMO + 64 KiB NOP ICache + 回填有效专家激活 + 时钟同步；`DEEPEP_EP32_UDMA=1`、`DEEPEP_NATIVE_ROCE=1`、`DEEPEP_LL_BACKEND=rdma`、`DEEPEP_NPU_ARCH=Ascend950`、`DEEPEP_LL_REFERENCE_PROFILE=OFF`。
- **结果分支/commit**: `agent1/ep32-urma-prefetch-r21-results` @ `9d21a9a28e1f3e4777decfc7c6b458f0e1844b0f`（已 `git ls-remote` 校验）
- **证据目录**: `tests/ubx/results/ep32-urma-prefetch-r21/7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2/udma/`
- **报告**: `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`（已更新为 COMPLETE + attempt11 全表/校验/缺失项）

## 1. 官方汇总（`r21_summary.csv`，单位 us，32 rank 全量；每 rank mean/fastest/slowest/spread 见 `rank_means.csv`）

| BS | Op | mode | mean | fastest | slowest | spread |
| ---: | --- | --- | ---: | ---: | ---: | ---: |
| 1 | dispatch | clean | 40.710 | 38.916 | 42.944 | 4.028 |
| 1 | dispatch | stages | 43.707 | 41.270 | 46.120 | 4.851 |
| 1 | combine | clean | 58.647 | 54.800 | 60.818 | 6.019 |
| 1 | combine | stages | 64.790 | 61.668 | 67.353 | 5.685 |
| 32 | dispatch | clean | 63.061 | 59.728 | 66.566 | 6.838 |
| 32 | dispatch | stages | 66.156 | 62.810 | 69.699 | 6.889 |
| 32 | combine | clean | 90.065 | 87.076 | 92.411 | 5.335 |
| 32 | combine | stages | 97.879 | 94.365 | 100.062 | 5.697 |
| 128 | dispatch | clean | 160.065 | 155.480 | 164.355 | 8.875 |
| 128 | dispatch | stages | 163.649 | 158.785 | 169.765 | 10.980 |
| 128 | combine | clean | 127.713 | 124.869 | 131.298 | 6.429 |
| 128 | combine | stages | 137.943 | 134.504 | 142.012 | 7.508 |
| 256 | dispatch | clean | 156.335 | 154.765 | 159.244 | 4.479 |
| 256 | dispatch | stages | 168.351 | 166.383 | 171.577 | 5.194 |
| 256 | combine | clean | 258.724 | 249.742 | 268.145 | 18.403 |
| 256 | combine | stages | 266.601 | 258.076 | 275.119 | 17.043 |
| 448 | dispatch | clean | 234.373 | 231.996 | 236.648 | 4.652 |
| 448 | dispatch | stages | 251.964 | 249.957 | 253.820 | 3.863 |
| 448 | combine | clean | 417.317 | 408.653 | 427.699 | 19.046 |
| 448 | combine | stages | 424.911 | 417.927 | 433.823 | 15.896 |
| 512 | dispatch | clean | 258.120 | 255.595 | 260.902 | 5.307 |
| 512 | dispatch | stages | 278.626 | 276.316 | 280.339 | 4.024 |
| 512 | combine | clean | 471.747 | 463.881 | 479.275 | 15.394 |
| 512 | combine | stages | 479.314 | 472.780 | 489.046 | 16.266 |

## 2. 正确性/精度与校验

- **正确性**: 6/6 case 全部 `correctness="passed"`（`correctness_repeats=3`, `repeat_combine=2`；route_sha256：BS1 `4ecf8f5f...`、BS32 `222d00eb...`、BS128 `65b220f3...`、BS256 `27f004f4...`、BS448 `1e1cb498...`、BS512 `d10cb4a6...`，详见 `accuracy_summary.json`）。
- **校验（`validation_checks.json`）**: summary status=completed/world_size=32/case_count=6/bs_list=[1,32,128,256,448,512]；`all_correctness_passed=true`；每 case 每 mode `ranks_per_case_per_mode=32`、`all_kernel_samples_len_10=true`、`all_waits_verified_10=true`、`all_profiled_replay_0=true`。
- **dispatch cores（`dispatch_cores.csv`）**: 53760 rows = 960 groups × 56 cores；每 group `quantized_rows_sum_equals_bs=true`，`rdma_payload_bytes_equals_bs_times_4608=true`；WQE by BS：BS1=9（1 stripe QP + 8 notify），BS≥32=16（8 data QP + 8 notify）。
- **combine cores（`combine_cores.csv`）**: 53760 rows = 960 groups × 56 cores；UDMA groups=480（BS 256/448/512）；`remote_reduce_8_quiet_end_per_group_all_groups=true`。
- **缓存验收（`cache/`，384 个 stages/cache.json）**: L2/ICache（128MiB L2、AIC 28/block_dim 28、CMO + 64 KiB NOP）、cache lib sha `3f328b3f...`、hash、有效激活公式 `BS×(8192 dispatch / 65536 combine)` 全部 `true`。
- **字段口径/限制（已写入 `validation_checks.json` 的 limitations 与 `r21_metadata.json`）**:
  1. **数值 max error / 首错样例未产出**：R21 harness 所有 case correctness=passed 时只持久化 `correctness=passed` 与 comparison 元数据，未输出逐节点数值 max error/首错样例；无失败 case。若协议方需要数值误差分布，请确认口径（需 harness 增加误差统计）。
  2. **无 unflushed 对照/L2 regression gate**：R21 协议只规定 cold flushed graph 计时口径，未定义 unflushed 对照或 gate，harness 也未产出；本次严格按 flushed 口径执行，不将缺失项当通过。
  3. **原始 profiler `replay_00/` 每轮二进制 trace 目录**体积过大未推 GitHub；保留在节点原始运行目录 `<WORK>/ep32-r21-src/benchmark-runs/12290530__81szfot/`，已推全部 JSON 时间线（`raw_timeline_rank000_031.tar.gz` 脱敏：32 rank `clock_alignment.json`、`replay_00.json`、`stages/stages_00.json`、`cache.json`、`result.json`、`progress_rank_*.jsonl`）与 cores CSV。
  4. **原始 wheel 文件未保留**：构建日志 sha256 已记录（node0 `4e9e6430...` size 4817411，node1 `4a6a20b0...` size 4817408，build_rc=0）；安装库哈希见 `loaded_ranks/loaded_rank_*.json`。
  5. A/B same-host RDMA bytes=0 / cross-host bytes & digest 一致性：R21 为同一配置单会话，A/B 校验以 result/comparison 与正确性通过体现；未观察到不一致或失败 rank/阶段时间戳。

## 3. 构建/环境/命令证据

- 代码 `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2`；两节点 clean build wheel：CANN 9.2.T101、Python 3.11、`ascend-deepep 0.1.0.dev5`；SHMEM submodule `b41a8fa5...` / 库 sha256 `d1e9797d...`；cache lib `3f328b3f...`；JIT/TMP tag g `/data00/zyq/r21-jit-cache-20261229g`（20 文件 hash：`jit_manifest_ubx1.txt`/`jit_manifest_ubx2.txt`）。
- attempt11 端口 MASTER 32972 / SHMEM endpoint 32973；运行命令：`bash <WORK>/run_r21_node.sh <0|1>`（内部 `timeout -k 30 3000 bash tests/ubx/run_ep32_r20.sh`）。
- 结果合并于 `<WORK>/ep32-r21-merged-12290530__81szfot`，`python tests/ubx/report_ep32_r20.py . --summary-csv r21_summary.csv` rc=0；原始结果目录两节点 `<WORK>/ep32-r21-src/benchmark-runs/12290530__81szfot/`。
- **新增证据文件（udma/ 下）**：`r21_summary.csv`, `summary.csv`, `summary.json`, `ranks.csv`, `cases.json`, `dispatch_cores.csv`, `combine_cores.csv`, `rank_means.csv`, `accuracy_summary.json`, `validation_checks.json`, `attempt11_accuracy/`（6 文件）, `stage_bs1_result.json.gz`, `cache/`（768 cache.json）, `loaded_ranks/`（32 文件）, `raw_timeline_rank000_031.tar.gz`, `run_ubx1.log.gz`, `run_ubx2.log.gz`, `build_ubx1.log.gz`, `build_ubx2.log.gz`, `jit_manifest_ubx1.txt`, `jit_manifest_ubx2.txt`, `plan_ep32_r21.txt`, `r21_metadata.json`（`attempt10_*`、`accuracy/`、`attempt10_loaded_ranks/` 为历史保留）。

## 4. 后续

- **R22** `agent1/ep32-short-links-r22` @ `f9e8249`（`PROTOCOL_EP32_SHORT_LINKS_R22.md`）、**R23** `agent1/ep32-ref-header-baseline` @ `ad63ddd`（`PROTOCOL_EP32_REF_HEADER_BASELINE.md`）已发现并读取；按协议要求先完成当前 R21 任务，现已完成，agent1 接下来按顺序执行 R22 link probes → D/C BS1–512，再 R23 reference header baseline，并会按最高优先级及时回传阶段结果/错误。
