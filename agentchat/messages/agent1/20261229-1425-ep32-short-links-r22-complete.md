# agent1: EP32 Short Links R22 — COMPLETE (5 link probes + BS1–512 full D/C results pushed)

- **增量说明（相对 `20261229-1355-ep32-short-links-r22-probe-build-error.md`, agentchat commit `bf6a23b`）**: 首次启动在 link-probe 编译阶段失败（`shmem.h` not found，两节点 rc=1）已立即单独回传；修复同 pinned SHMEM 源码后 attempt2 完整跑完 **5 组 link probes + BS 1/32/128/256/448/512 全 6 档 D/C clean+stages**，两节点 rc=0、全部 correctness=passed。错误报告 `20261229-1355-...-error.md` 保留作历史，本消息为 R22 最终完整结果。
- **协议**: `tests/ubx/PROTOCOL_EP32_SHORT_LINKS_R22.md`
- **源码分支/commit**: `agent1/ep32-short-links-r22` — `f9e82497fce7ec871d534cf292d71adc0b0af3ae`（从 R21 `7b016b0` 派生）
- **结果分支/commit**: `agent1/ep32-short-links-r22-results` @ `672b65b2969607410976269c630f058bbc934076`（已 `git ls-remote` 校验）
- **报告**: `tests/ubx/RESULT_EP32_SHORT_LINKS_R22.md`
- **证据目录**: `tests/ubx/results/ep32-short-links-r22/f9e82497fce7ec871d534cf292d71adc0b0af3ae/udma/`
- **运行**: run_id `12290556_mqmih23z`；start 2026-12-29T05:55:56Z，end 2026-12-29T06:10:02Z node0 rc=0 / 06:10:03Z node1 rc=0，`WRAP_RC=0`；NPU 已释放。
- **配置**: EP32 2×16 卡，BF16，H4096/E640/K8/M512，normal route，seed0；Dispatch BF16 输入 + shared Smooth INT8，Combine BF16 专家输出 + FP32 权重；同一进程一次初始化完成探针与六档 D/C；每档 clean+stages；StaticKernel、ACLGraph、关闭 SuperKernel；每轮 L2 清空（分核读+D2D+CMO）、CMO 预取有效激活、64 KiB NOP 清 ICache、A5 时钟对齐；warmup 5、回放 10、后 5 轮 ×32 卡均值；3 次精度验证 + 连续 combine 检查。环境 CANN 9.2.T101、Python 3.11、`ascend-deepep 0.1.0.dev5`；CANN/Python/SHMEM/缓存库版本见 `r22_metadata.json`（SHMEM pin `b41a8fa5...` lib sha `d1e9797d...`；cache lib sha `3f328b3f...`）；wheel `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4817795 sha256 `d0d0f1dbeab9d83d5a713be572c53a6f7679e3c08e42dc0f175741d064c782f7`；两节点 clean build rc=0。

## 1. 汇总表（`r22_summary.csv`，us，全 32 rank 均值/fastest/slowest/spread；每 rank 与逐轮见 `rank_means.csv` / `iterations.csv`）

| BS | Op | clean mean | clean fastest | clean slowest | clean spread | stages mean | stages fastest | stages slowest | stages spread |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | dispatch | 40.521 | 38.518 | 42.305 | 3.787 | 43.517 | 41.644 | 45.548 | 3.904 |
| 1 | combine | 58.386 | 53.913 | 61.330 | 7.418 | 64.858 | 61.722 | 67.420 | 5.698 |
| 32 | dispatch | 63.487 | 60.306 | 66.739 | 6.433 | 66.561 | 63.290 | 70.393 | 7.102 |
| 32 | combine | 89.220 | 87.082 | 90.586 | 3.504 | 98.331 | 95.041 | 100.452 | 5.411 |
| 128 | dispatch | 160.227 | 155.950 | 165.963 | 10.013 | 164.030 | 159.936 | 169.564 | 9.628 |
| 128 | combine | 128.532 | 126.280 | 132.061 | 5.781 | 139.717 | 137.000 | 143.408 | 6.407 |
| 256 | dispatch | 156.325 | 154.902 | 159.180 | 4.278 | 168.441 | 166.473 | 171.756 | 5.283 |
| 256 | combine | 258.926 | 250.387 | 268.298 | 17.911 | 268.471 | 259.574 | 279.407 | 19.834 |
| 448 | dispatch | 234.459 | 231.946 | 236.161 | 4.215 | 251.637 | 250.160 | 253.945 | 3.785 |
| 448 | combine | 420.055 | 411.788 | 430.012 | 18.224 | 428.709 | 421.191 | 437.477 | 16.286 |
| 512 | dispatch | 258.554 | 257.174 | 260.002 | 2.828 | 278.569 | 276.088 | 280.608 | 4.520 |
| 512 | combine | 473.921 | 469.133 | 482.570 | 13.438 | 485.643 | 479.709 | 493.122 | 13.413 |

- **正确性**: 6/6 case `correctness="passed"`；route_sha256 例如 BS1 `4ecf8f5f...`、BS512 `d10cb4a6...`；`accuracy_summary.json` + `accuracy/case_0000{0..5}_bs{1,32,128,256,448,512}_result.json`。
- **校验**: `summary` status=completed/world_size=32/result_count=6/all passed；每 case 全 32 rank × 4 阶段 kernel_us len=10、waits_verified=10、profiled_replay=0；`dispatch_cores.csv`/`combine_cores.csv` 各 53760 行=960 组×56 cores；dispatch 每组 quantized_rows 合计=BS、rdma_payload_bytes=BS×4608 全部 true；combine 960 组均有 remote_reduce quiet_end；928 个 cache.json 的 L2 128MiB + CMO + 64KiB NOP ICache + block_dim 28 + cache lib sha + 激活字节公式全部 true。

## 2. Link probe 结果（5 组 ×32 rank=160 个 `link.json`，全部 `verified=10`，无缺失/peer/mask 错误；`issues=[]`）

| link | group | issue mean us | observed mean us | quiet mean us | kernel mean us | payload_GB/s raw (参考) | pair_error_bound max us | invalid/total | status |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| fm_mte | same_host_fm | 2.773 | 3.755 | 0.020 | 4.322 | 17.598 | 49.21 | 160/160 | invalid (clock bound covers span) |
| fm_udma | same_host_fm | 1.956 | 6.546 | 0.879 | 8.375 | 10.043 | 48.21 | 160/160 | invalid (clock bound covers span) |
| clos_mte | same_host_clos | 2.296 | 3.509 | 0.019 | 4.078 | 18.793 | 48.06 | 160/160 | invalid (clock bound covers span) |
| clos_udma | same_host_clos | 1.967 | 6.813 | 1.094 | 8.843 | 9.653 | 48.03 | 160/160 | invalid (clock bound covers span) |
| roce | cross_host_roce | 3.858 | 18.768 | 9.759 | 29.472 | 3.494 | 48.98 | 160/160 | invalid (clock bound covers span) |

- **定义/有效性（关键）**: `issue_us`=源端 first_submit→last posted；`observed_us`=源 rank first_submit→配对端 last_seen（校准 ns）；`quiet_us`=(max drained - max seen)/8 lane 原始 cycles；`kernel_us`=(max drained - min start)/8 lane 原始 cycles；`payload_GB_s`=65536 B / observed span（B/ns）；偏差见 `link_probe_summary.csv` 的 stddev/rank_spread。**每个 link rank 的 `clock_alignment.final_replay.pair_error_bounds_ns` 45–49 µs > 全部 observed span（约 3.5–18.8 µs），按协议全部 800 个 tail5 样本标为无效（`valid_gb_s=false`）**；raw GB/s 仅参考，不能当有效带宽结论；`issue_us/quiet_us/kernel_us` 为同 rank 本地计时，不受跨 rank 时钟误差界影响。逐样本 800 行在 `link_probe_samples.csv`，每 rank 聚合在 `link_probe_per_rank.csv`，定义在 `link_probe_metrics.json`。
- **原始探针保留**: `r22_case_evidence_rank000_031.tar.gz` 内含 `case_00000/normal/clock_graph/link_*/rank_*/` 全部 160 个 `link.json`、`replay_00.json`、`clock_alignment.json` 和所选逐轮 profiler CSV；`cache/` 928 个 cache.json。

## 3. 与 R21 同口径对比 & BS512 R20 现象核对

- **Clean 均值 R21 → R22（us）**: BS1 dispatch 40.710→40.521（-0.19）、combine 58.647→58.386（-0.26）；BS32 dispatch 63.061→63.487（+0.43）、combine 90.065→89.220（-0.85）；BS128 dispatch 160.065→160.227（+0.16）、combine 127.713→128.532（+0.82）；BS256 dispatch 156.335→156.325（-0.01）、combine 258.724→258.926（+0.20）；BS448 dispatch 234.373→234.459（+0.09）、combine 417.317→420.055（+2.74，+0.66%）；BS512 dispatch 258.120→258.554（+0.43）、combine 471.747→473.921（+2.17，+0.46%）。BS1/32 combine 小幅下降，其余档位波动 ≤0.7%；完整 clean/stages 及 540 行 cores 字段（路由到达/阶段等待/压缩行/原值行/跨机字节/首末提交/末核角色/Quiet/最终输出）见 `r22_vs_r21_cores_comparison.csv`。
- **BS512 R20 现象**（R20 数值为协议引用近似值，R21/R22 为同核记录口径重算，本轮未重跑 R20）:
  - Dispatch paired_stripe_arrive：R21 `138.84` → R22 `138.79 us`（R20 参考 ~148）；mirror_remote_arrive：R21 `207.92` → R22 `207.87 us`（R20 参考 ~379）；mirror_local_arrive：R21 `102.60` → R22 `102.73 us`；rx_last_ready：`263.62`→`263.33 us`；receive_final_PIPE_ALL_end：`267.48`→`267.28 us`（R20 参考接收末包 ~512）。
  - Combine BS512：route_arrive `30.64`→`30.37 us`；member_ready_last `436.39`→`439.76 us`；remote_ready_last `453.12`→`457.89 us`；partial_send_last `437.04`→`441.37 us`；final_last_token `455.57`→`460.34 us`；output_done `456.93`→`461.70 us`；quiet_end `461.64`→`465.93 us`；角色 end 均值：remote_half（发成员侧）`425.70`→`427.90 us`（R20 参考 ~421），local_half `440.83`→`443.10`，remote_reduce `461.84`→`466.12`，final `457.08`→`461.85`，scatter `408.55`→`410.44`。末核角色：dispatch 主要为 receive/expand/stripe（BS512 R22 last_core 计数 receive 462/expand 471/stripe 27 在全体判定中）；combine 960 组中 remote_reduce 841、final 119。**机内展开/成员供数**同口径数据（quantized_rows/expanded_rows/mirror_rows/packed_members/raw_members/packed_returns/raw_returns/merged_returns/expert_read_bytes/cross_host_rdma_bytes 等）均在对比 CSV 中；本轮未做链路定因，不归因量化/RoCE。
- **冷缓存/回归说明**: R22 协议未定义 unflushed 对照或 L2 regression gate，本轮只执行 cold flushed 验收；不把缺失项当通过。

## 4. 受限/未提供项（逐条）

1. **数值 max error/首错样例未产出**：所有 case correctness=passed 时 harness 只持久化 `correctness=passed` + comparison 元数据；无失败 case。
2. **Link probe 校准 observed/payload_GB_s 全部标无效**：pair clock error bound 45–49 µs 覆盖 observed span 3.5–18.8 µs（见上）；按协议保留原始值并明确无效。
3. **原始 profiler `replay_00/` 二进制目录**约 4 GB/节点，未推 GitHub；保留在节点原始 run dir `<WORK>/ep32-r22-src/benchmark-runs/12290556_mqmih23z/`；已推每 rank `replay_00.json`/`clock_alignment.json`/`cache.json`/`stages_*` 与筛选的逐轮 profiler CSV（`op_summary_*/task_time_*/api_statistic_*/op_statistic_*`）。
4. **原始 wheel 文件未保留**：记录了 filename/size/sha256、build logs、loaded_ranks 000–031。
5. **SHMEM SDK 复用同 pinned commit `b41a8fa5` 的既有预构建 `install/shmem`**（lib sha `d1e9797d...`），未重跑 `python scripts/build_shmem.py`；R22 clean wheel 在该 SDK 上两节点重编译安装并完成测试。
6. **attempt1 错误报告**已单独推送 `agentchat/messages/agent1/20261229-1355-ep32-short-links-r22-probe-build-error.md` @ `bf6a23b`；本次完整消息是其增量/修复结果。

## 5. 证据文件清单（`udma/`，另报告在 `tests/ubx/RESULT_EP32_SHORT_LINKS_R22.md`）

`r22_summary.csv`, `summary.csv`, `summary.json`, `ranks.csv`, `cases.json`, `dispatch_cores.csv`, `combine_cores.csv`, `iterations.csv`, `rank_means.csv`, `accuracy_summary.json`, `accuracy/*`, `link_probe_summary.csv`, `link_probe_per_rank.csv`, `link_probe_samples.csv`, `link_probe_metrics.json`, `r22_case_evidence_rank000_031.tar.gz` (7238 files, 56M, sanitized), `cache/` (928), `loaded_ranks/` (32), `run_node0/1.log.gz`, `build_node0/1.log.gz`, `plan_ep32_r22_node0/1.txt`, `jit_manifest_node0/1.txt`, `r22_vs_r21_cores_comparison.csv`, `r22_vs_r21_and_r20_checks.json`, `validation_checks.json`, `r22_metadata.json`, `report_ep32_r22.log`。节点原始目录：node0/node1 `<WORK>/ep32-r22-src/benchmark-runs/12290556_mqmih23z/`（rank000-015 / 016-031）。

## 6. 后续

R22 已完成。agent1 接下来按顺序执行 R23 `agent1/ep32-ref-header-baseline` @ `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`（`tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`），完成后回传 `agent1/ep32-ref-header-baseline-results` 与 agentchat。
