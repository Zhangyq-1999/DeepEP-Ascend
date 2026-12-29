# Round 22 · EP32 短消息启动与小批量回传 — RESULT

- **协议**: `tests/ubx/PROTOCOL_EP32_SHORT_LINKS_R22.md`
- **源码分支/commit**: `agent1/ep32-short-links-r22` — `f9e82497fce7ec871d534cf292d71adc0b0af3ae`（从 R21 `7b016b0cd84897e987d0b4cab26ce4c6fe60a4e2` 派生）
- **结果分支**: `agent1/ep32-short-links-r22-results`
- **证据目录**: `tests/ubx/results/ep32-short-links-r22/f9e82497fce7ec871d534cf292d71adc0b0af3ae/udma/`
- **状态**: **COMPLETE — attempt2（run `12290556_mqmih23z`）完成 5 组 link probes + BS 1/32/128/256/448/512 全 6 档 D/C clean+stages；两节点 rc=0，全部 correctness=passed**。
- **两机退出码**: node0 `[R22_END] 2026-12-29T06:10:02Z rc=0`，node1 `[R22_END] 2026-12-29T06:10:03Z rc=0`，`WRAP_RC=0`。NPU 已释放。
- **attempt1 失败记录（保留）**: 首次启动在 link probe 编译阶段失败：`tests/ubx/ep32_link_probe.asc:5:10: fatal error: 'shmem.h' file not found`，两节点 rc=1；原因 R22 checkout 的 `third-party/shmem` 只有预构建 `install` 符号链接，缺少 `include/shmem.h`；已立即回传 `agentchat/messages/agent1/20261229-1355-ep32-short-links-r22-probe-build-error.md`（agentchat commit `bf6a23b`）。修复：用同 pinned commit `b41a8fa5` 的完整 SHMEM 源码填充 `third-party/shmem` 的 `include/src`（保留已构建的 `install/shmem` SDK），复测编译通过后 attempt2 完整成功；无 `dc-only/` 独立运行，探针与 D/C 在同一进程完成。

## 1. 配置/流程

- EP32 两机各 16 张 UBX 950，单进程一次初始化完成 FM/Clos/RoCE 短消息探针及 BS 1/32/128/256/448/512 六档 D/C（`init_count=1`）；normal route，seed0，H4096/E640/K8/M512；Dispatch BF16 输入 + shared Smooth INT8，Combine BF16 专家输出 + FP32 权重。
- 每档 D/C 均采 clean 和 stages；StaticKernel、ACLGraph、关闭 SuperKernel；每轮同流依次 L2 清空（分核读/独立源目标 D2D/第三块 CMO）、CMO 预取有效激活、64 KiB NOP 清 ICache、A5 时钟对齐、被测 kernel；预热 5、回放 10、取后 5 轮 × 32 卡均值；3 次精度验证 + 连续 combine 检查（`correctness_repeats=3`, `repeat_combine=2`）。
- 环境：CANN 9.2.T101，Python 3.11 `<WORK>/ep32-round5-venv/bin/python`，`ascend-deepep 0.1.0.dev5`；`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF`；`HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1`；MASTER_PORT=33072，SHMEM endpoint 33073，JIT/TMP tag `<WORK>/r22-jit-cache-20261229a`（日志/元信息内已脱敏为 `<WORK>`）。`SPOT_CACHE_LIB` sha256 `3f328b3f...`。
- 构建：两节点 R22 clean `pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall` rc=0；wheel `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4817795 sha256 `d0d0f1dbeab9d83d5a713be572c53a6f7679e3c08e42dc0f175741d064c782f7`；build log sha256（gz）记录在 `r22_metadata.json`。SHMEM submodule pin `b41a8fa560b03ddfd9001052cd6002c6a28de809`，SDK lib sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`；JIT manifest `jit_manifest_node0/1.txt`。
- 合并两机 rank 后运行 `python tests/ubx/report_ep32_r20.py <merged_run_dir> --summary-csv r22_summary.csv` rc=0。

## 2. 汇总表（`r22_summary.csv`，us，全 32 rank 均值/fastest/slowest/spread）

| BS | Op | mode | mean us | fastest us | slowest us | spread us |
| ---: | --- | --- | ---: | ---: | ---: | ---: |
| 1 | dispatch | clean | 40.521 | 38.518 | 42.305 | 3.787 |
| 1 | dispatch | stages | 43.517 | 41.644 | 45.548 | 3.904 |
| 32 | dispatch | clean | 63.487 | 60.306 | 66.739 | 6.433 |
| 32 | dispatch | stages | 66.561 | 63.290 | 70.393 | 7.102 |
| 128 | dispatch | clean | 160.227 | 155.950 | 165.963 | 10.013 |
| 128 | dispatch | stages | 164.030 | 159.936 | 169.564 | 9.628 |
| 256 | dispatch | clean | 156.325 | 154.902 | 159.180 | 4.278 |
| 256 | dispatch | stages | 168.441 | 166.473 | 171.756 | 5.283 |
| 448 | dispatch | clean | 234.459 | 231.946 | 236.161 | 4.215 |
| 448 | dispatch | stages | 251.637 | 250.160 | 253.945 | 3.785 |
| 512 | dispatch | clean | 258.554 | 257.174 | 260.002 | 2.828 |
| 512 | dispatch | stages | 278.569 | 276.088 | 280.608 | 4.520 |
| 1 | combine | clean | 58.386 | 53.913 | 61.330 | 7.418 |
| 1 | combine | stages | 64.858 | 61.722 | 67.420 | 5.698 |
| 32 | combine | clean | 89.220 | 87.082 | 90.586 | 3.504 |
| 32 | combine | stages | 98.331 | 95.041 | 100.452 | 5.411 |
| 128 | combine | clean | 128.532 | 126.280 | 132.061 | 5.781 |
| 128 | combine | stages | 139.717 | 137.000 | 143.408 | 6.407 |
| 256 | combine | clean | 258.926 | 250.387 | 268.298 | 17.911 |
| 256 | combine | stages | 268.471 | 259.574 | 279.407 | 19.834 |
| 448 | combine | clean | 420.055 | 411.788 | 430.012 | 18.224 |
| 448 | combine | stages | 428.709 | 421.191 | 437.477 | 16.286 |
| 512 | combine | clean | 473.921 | 469.133 | 482.570 | 13.438 |
| 512 | combine | stages | 485.643 | 479.709 | 493.122 | 13.413 |

每 rank 明细见 `rank_means.csv`（768 行），逐轮明细见 `iterations.csv`（7680 行，iteration 0-9，5-9 为计分样本，含 `all_rank_iteration_mean_us`）。正确性全部 6/6 `correctness="passed"`；route_sha256 见 `accuracy_summary.json`（如 BS1 `4ecf8f5f...`；BS512 `d10cb4a6...`）。

## 3. Link probe 结果（`case_00000/normal/clock_graph/link_*/rank_*/link.json`，160 文件，所有 `verified=10`，无缺失/无 peer/mask 错误）

- 配置核对：FM XOR1、Clos XOR4，各测 MTE/UDMA；跨机 XOR16 只测 RoCE；每方向 8 核各发 8192 B 数据 + 32 B 通知，每 QP 独占一核；tail=5–9，每源 rank 有效数据 65536 B。`issues=[]`，`all_verified_10=true`。
- 定义：`issue_us`=源端 first_submit→last posted（pair_samples）；`observed_us`=源 rank first_submit→对端 last_seen（校准后 ns）；`quiet_us`=(max drained - max seen)/8 lane 原始 cycles；`kernel_us`=(max drained - min start)/8 lane 原始 cycles；`payload_GB_s`=65536 B / 校准 observed span（B/ns）；偏差同时给 pooled stddev 与 rank mean spread；每个样本保留时钟误差界。
- **时钟误差界/有效性（关键）**: 每个 rank 的 `clock_alignment.final_replay.pair_error_bounds_ns` 最大约 45–49 µs，而全部 link 的 `observed_us` 仅约 3.5–18.8 µs，即校准时差被误差界覆盖。按协议要求 **全部 800 个后五轮样本的有效载荷 GB/s 标为无效（`valid_gb_s=false`）**；`payload_GB_s` 仅列出原始参考值，不可作为精确带宽结论。`issue_us`/`quiet_us`/`kernel_us` 来自同 rank 本地计时，不受跨 rank 时钟误差界影响，单独报告。

| link | group | issue_mean us | observed_mean us | quiet_mean us | kernel_mean us | payload_GB/s (raw, invalid?) | pair_err_max us | invalid samples | status |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| fm_mte | same_host_fm | 2.773 | 3.755 | 0.020 | 4.322 | 17.598 | 49.21 | 160/160 | invalid_clock_error_bound_covers_span |
| fm_udma | same_host_fm | 1.956 | 6.546 | 0.879 | 8.375 | 10.043 | 48.21 | 160/160 | invalid_clock_error_bound_covers_span |
| clos_mte | same_host_clos | 2.296 | 3.509 | 0.019 | 4.078 | 18.793 | 48.06 | 160/160 | invalid_clock_error_bound_covers_span |
| clos_udma | same_host_clos | 1.967 | 6.813 | 1.094 | 8.843 | 9.653 | 48.03 | 160/160 | invalid_clock_error_bound_covers_span |
| roce | cross_host_roce | 3.858 | 18.768 | 9.759 | 29.472 | 3.494 | 48.98 | 160/160 | invalid_clock_error_bound_covers_span |

偏差（stddev = 800 个 tail5 样本总体标准差；rank_spread = 每 rank tail5 均值 max-min）：

| link | issue stddev | issue rank spread | observed stddev | observed rank spread | quiet stddev | quiet rank spread | kernel stddev | kernel rank spread |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| fm_mte | 0.155 | 0.466 | 0.341 | 1.337 | 0.001 | 0.002 | 0.398 | 1.278 |
| fm_udma | 0.119 | 0.352 | 0.366 | 1.478 | 0.318 | 0.895 | 0.235 | 0.880 |
| clos_mte | 0.112 | 0.273 | 0.271 | 1.495 | 0.001 | 0.001 | 0.278 | 1.433 |
| clos_udma | 0.135 | 0.334 | 0.405 | 1.717 | 0.482 | 1.357 | 0.269 | 0.905 |
| roce | 0.153 | 0.339 | 0.432 | 1.248 | 0.630 | 1.585 | 0.479 | 0.919 |

- 原始逐样本 800 行（含 `span_ns`, `pair_error_bound_ns`, `global_max_error_ns`, `error_covers_span`, `valid_gb_s`）见 `link_probe_samples.csv`；每 rank tail5 聚合见 `link_probe_per_rank.csv`；定义与汇总见 `link_probe_metrics.json`。
- 观察（仅供非带宽归因）：同机 MTE 下发/观测/整核 ~2.8/3.8/4.3 µs（FM）、~2.3/3.5/4.1 µs（Clos）；UDMA 下发较短（~2.0 µs）但 quiet/整核较长（FM ~8.4 µs，Clos ~8.8 µs）；跨机 RoCE ~3.9/18.8/29.5 µs（quiet ~9.8 µs）。上述 observed/GB/s 因时钟误差界覆盖仅作参考，不替代持续峰值测量。

## 4. 与 R21 同口径对比 & BS512 R20 现象核对

Clean 均值 R21 vs R22（完整 clean+stages 及全部 cores 字段 540 行对比见 `r22_vs_r21_cores_comparison.csv`）：

| BS | Op | mode | R21 mean us | R22 mean us | delta (R22-R21) us | pct |
| ---: | --- | --- | ---: | ---: | ---: | ---: |
| 1 | dispatch | clean | 40.710 | 40.521 | -0.188 | -0.46% |
| 1 | dispatch | stages | 43.707 | 43.517 | -0.190 | -0.44% |
| 32 | dispatch | clean | 63.061 | 63.487 | +0.425 | +0.67% |
| 32 | dispatch | stages | 66.156 | 66.561 | +0.406 | +0.61% |
| 128 | dispatch | clean | 160.065 | 160.227 | +0.162 | +0.10% |
| 128 | dispatch | stages | 163.649 | 164.030 | +0.381 | +0.23% |
| 256 | dispatch | clean | 156.335 | 156.325 | -0.009 | -0.01% |
| 256 | dispatch | stages | 168.351 | 168.441 | +0.089 | +0.05% |
| 448 | dispatch | clean | 234.373 | 234.459 | +0.085 | +0.04% |
| 448 | dispatch | stages | 251.964 | 251.637 | -0.327 | -0.13% |
| 512 | dispatch | clean | 258.120 | 258.554 | +0.434 | +0.17% |
| 512 | dispatch | stages | 278.626 | 278.569 | -0.057 | -0.02% |
| 1 | combine | clean | 58.647 | 58.386 | -0.260 | -0.44% |
| 1 | combine | stages | 64.790 | 64.858 | +0.067 | +0.10% |
| 32 | combine | clean | 90.065 | 89.220 | -0.845 | -0.94% |
| 32 | combine | stages | 97.879 | 98.331 | +0.452 | +0.46% |
| 128 | combine | clean | 127.713 | 128.532 | +0.819 | +0.64% |
| 128 | combine | stages | 137.943 | 139.717 | +1.773 | +1.29% |
| 256 | combine | clean | 258.724 | 258.926 | +0.201 | +0.08% |
| 256 | combine | stages | 266.601 | 268.471 | +1.870 | +0.70% |
| 448 | combine | clean | 417.317 | 420.055 | +2.738 | +0.66% |
| 448 | combine | stages | 424.911 | 428.709 | +3.798 | +0.89% |
| 512 | combine | clean | 471.747 | 473.921 | +2.174 | +0.46% |
| 512 | combine | stages | 479.314 | 485.643 | +6.329 | +1.32% |

- **BS1/32 重点**：BS1 combine clean 58.386 vs R21 58.647 us（-0.26 us，-0.44%），BS32 combine clean 89.220 vs 90.065 us（-0.85 us，-0.94%），小批量 combine 略有下降；BS1/32 dispatch 变化 +0.02/-0.19 us（+0.05%/-0.47%），在噪声量级。其余档位 combine BS128/448/512 分别 +0.82/+2.74/+2.17 us（+0.64%/+0.66%/+0.46%），dispatch 变化 <=0.43 us（<=0.68%）；未出现超过 5 us/20% 的冷缓存式回归（注：R22 未定义 unflushed 对照，不能替代热缓存对照）。
- **末尾核对/阶段等待/压缩行/原值行/首末提交/末核/Quiet/最终输出**（关键字段，BS1/32/512 明细）：

| op | BS | metric | R21 | R22 | delta |
| --- | ---: | --- | ---: | ---: | ---: |
| dispatch | 512 | udma_first_submit_us | 136.266 | 136.228 | -0.038 |
| dispatch | 512 | udma_last_submit_us | 198.338 | 198.347 | +0.009 |
| combine | 1 | route_arrive_us | 13.861 | 14.027 | +0.166 |
| combine | 1 | route_wait_ticks_us | 6.137 | 6.180 | +0.043 |
| combine | 1 | member_poll_ticks_us | 0.121 | 0.092 | -0.029 |
| combine | 1 | half_wait_ticks_us | 0.169 | 0.186 | +0.017 |
| combine | 1 | final_poll_ticks_us | 0.557 | 0.551 | -0.006 |
| combine | 1 | packed_members | 6.781 | 0.000 | -6.781 |
| combine | 1 | raw_members | 0.000 | 6.781 | +6.781 |
| combine | 1 | packed_returns | 1.000 | 0.000 | -1.000 |
| combine | 1 | raw_returns | 0.000 | 1.000 | +1.000 |
| combine | 1 | cross_host_rdma_bytes | 6496.000 | 8544.000 | +2048.000 |
| combine | 1 | first_wqe_us | 5.630 | 5.762 | +0.133 |
| combine | 1 | last_wqe_us | 9.298 | 9.393 | +0.095 |
| combine | 1 | quiet_end_us | 30.931 | 30.867 | -0.064 |
| combine | 1 | output_done_us | 9.076 | 9.090 | +0.014 |
| combine | 32 | route_arrive_us | 15.903 | 16.078 | +0.174 |
| combine | 32 | route_wait_ticks_us | 6.979 | 7.049 | +0.070 |
| combine | 32 | member_poll_ticks_us | 3.300 | 3.362 | +0.062 |
| combine | 32 | half_wait_ticks_us | 1.557 | 1.524 | -0.032 |
| combine | 32 | final_poll_ticks_us | 2.724 | 2.766 | +0.042 |
| combine | 32 | packed_members | 222.562 | 222.562 | +0.000 |
| combine | 32 | raw_members | 0.000 | 0.000 | +0.000 |
| combine | 32 | packed_returns | 31.938 | 0.562 | -31.375 |
| combine | 32 | raw_returns | 0.031 | 31.406 | +31.375 |
| combine | 32 | cross_host_rdma_bytes | 199296.000 | 263552.000 | +64256.000 |
| combine | 32 | first_wqe_us | 6.449 | 6.522 | +0.073 |
| combine | 32 | last_wqe_us | 35.172 | 35.165 | -0.007 |
| combine | 32 | quiet_end_us | 57.844 | 57.870 | +0.026 |
| combine | 32 | output_done_us | 43.403 | 43.324 | -0.079 |
| combine | 512 | route_arrive_us | 30.639 | 30.365 | -0.273 |
| combine | 512 | route_wait_ticks_us | 10.723 | 10.521 | -0.202 |
| combine | 512 | member_poll_ticks_us | 108.001 | 108.455 | +0.454 |
| combine | 512 | half_wait_ticks_us | 36.389 | 35.772 | -0.617 |
| combine | 512 | final_poll_ticks_us | 14.342 | 15.041 | +0.699 |
| combine | 512 | packed_members | 3587.562 | 3587.562 | +0.000 |
| combine | 512 | raw_members | 0.000 | 0.000 | +0.000 |
| combine | 512 | packed_returns | 510.281 | 510.281 | +0.000 |
| combine | 512 | raw_returns | 0.906 | 0.906 | +0.000 |
| combine | 512 | cross_host_rdma_bytes | 3183808.000 | 3183808.000 | +0.000 |
| combine | 512 | udma_first_submit_us | 12.210 | 12.728 | +0.517 |
| combine | 512 | udma_last_submit_us | 128.615 | 127.939 | -0.676 |
| combine | 512 | first_wqe_us | 17.974 | 17.677 | -0.298 |
| combine | 512 | last_wqe_us | 436.975 | 441.243 | +4.268 |
| combine | 512 | quiet_end_us | 461.641 | 465.932 | +4.292 |
| combine | 512 | output_done_us | 456.928 | 461.703 | +4.774 |

- **末核角色占比（按 (rank, iteration) 组统计 last_core=1 的行）**：

| op | BS | criterion | R21 fraction | R22 fraction |
| --- | ---: | --- | ---: | ---: |
| dispatch | 1 | last_core=expand | 0.169 | 0.156 |
| dispatch | 1 | last_core=receive | 0.700 | 0.675 |
| dispatch | 1 | last_core=stripe | 0.131 | 0.169 |
| dispatch | 32 | last_core=expand | 0.181 | 0.194 |
| dispatch | 32 | last_core=receive | 0.819 | 0.806 |
| dispatch | 512 | last_core=expand | 0.750 | 0.794 |
| dispatch | 512 | last_core=receive | 0.250 | 0.206 |
| combine | 1 | last_core=remote_reduce | 1.000 | 1.000 |
| combine | 32 | last_core=final | 0.006 |  |
| combine | 32 | last_core=remote_reduce | 0.994 | 1.000 |
| combine | 512 | last_core=final | 0.250 | 0.287 |
| combine | 512 | last_core=remote_reduce | 0.750 | 0.713 |

  Dispatch 末核以 receive/expand 为主，BS512 R22 末核仍多为跨机相关 receive；combine 末核几乎全为 remote_reduce（841/960 组），final 约 119/960；整体角色结构与 R21 一致。
- **BS512 R20 现象核对**（R20 参考值来自协议引用的近似值；R21/R22 为相同核记录口径重算；R20 未在本轮重跑）：

| metric | R21 us | R22 us | R22-R21 us | R20 reference us |
| --- | ---: | ---: | ---: | ---: |
| Dispatch paired_stripe_arrive | 138.835 | 138.788 | -0.047 | ~148 |
| Dispatch mirror_remote_arrive | 207.919 | 207.866 | -0.053 | ~379 |
| Dispatch mirror_local_arrive | 102.599 | 102.733 | +0.133 | - |
| Dispatch rx_last_ready | 263.620 | 263.333 | -0.287 | - |
| Dispatch receive_final_PIPE_ALL_end | 267.477 | 267.276 | -0.201 | ~512 |
| Dispatch rdma_quiet_end | 164.431 | 164.628 | +0.197 | - |
| Combine route_arrive | 30.639 | 30.365 | -0.273 | - |
| Combine member_ready_last | 436.393 | 439.756 | +3.363 | - |
| Combine remote_ready_last | 453.122 | 457.895 | +4.773 | - |
| Combine partial_send_last | 437.043 | 441.370 | +4.327 | - |
| Combine final_last_token | 455.573 | 460.343 | +4.770 | - |
| Combine output_done | 456.928 | 461.703 | +4.774 | - |
| Combine quiet_end | 461.641 | 465.932 | +4.292 | - |
| Combine role remote_half end | 425.704 | 427.903 | +2.199 | ~421 (发成员核) |
| Combine role local_half end | 440.835 | 443.103 | +2.269 | - |
| Combine role remote_reduce end | 461.835 | 466.121 | +4.286 | - |
| Combine role final end | 457.079 | 461.852 | +4.774 | - |
| Combine role scatter end | 408.551 | 410.439 | +1.888 | - |

  R22 BS512 Dispatch 配对条带最晚观测 138.79 us（低于 R20 参考 148），远端镜像 207.87 us（低于 R20 参考 379），接收末包 `receive_final_PIPE_ALL_end` 267.28 us（低于 R20 参考 512）；Combine 发成员侧 `remote_half` 角色 end 427.90 us（接近 R20 参考 421；`remote_reduce` end 466.12 us）。**先查机内展开/成员供数**：本证据 `r22_vs_r21_cores_comparison.csv` 提供 `quantized_rows/expanded_rows/mirror_rows` 与 `packed_members/raw_members/packed_returns/raw_returns/merged_returns/cross_host_rdma_bytes/expert_read_bytes` 全部同口径数据；本轮未做链路定因结论，不把时间差归因于量化或 RoCE。

## 5. 校验与受限项

- 校验文件 `validation_checks.json`：summary status=completed/world_size=32/case_count=6/all_correctness_passed=true；每 case 全 32 rank × 4 阶段 kernel_us len=10、waits_verified=10、profiled_replay=0；dispatch/combine cores 各 53760 行 = 960 组 × 56 cores；dispatch 每组 quantized_rows 合计=BS、rdma_payload_bytes 合计=BS×4608（全部 true）；combine 960 组均有 remote_reduce quiet_end 记录（true）；cache 928 个 cache.json 的 L2/ICache/库 sha/激活字节公式全部 true。
- **受限/未提供项（逐条，不能视为通过）**：
  1. 数值 max error/首错样例：所有 correctness=passed 时 harness 只存 `correctness=passed` 与 comparison 元数据，未输出数值 max error/首错样例。
  2. Link probe 的校准 observed_us/payload_GB_s 因 pair error bound（45–49 us）覆盖 observed span（3.5–18.8 us），按协议全部标无效；仅原始参考值保留，issue/quiet/kernel 本地计时另报。
  3. 原始 profiler `replay_00/` 二进制目录体积约 4 GB/节点，未推 GitHub；保留在节点原始运行目录 `<WORK>/ep32-r22-src/benchmark-runs/12290556_mqmih23z/`。已推每 rank 的 `replay_00.json`、`clock_alignment.json`、`cache.json`、`stages_*` 和筛选的逐轮 profiler CSV（`op_summary_*/task_time_*/api_statistic_*/op_statistic_*`）。
  4. 原始 wheel 文件未保留；已记录 wheel filename/size/sha256、build logs、loaded_ranks 32 份。
  5. SHMEM SDK 复用同 pinned commit `b41a8fa5` 的既有预构建 `install/shmem`（lib sha `d1e9797d...`），未重跑 `python scripts/build_shmem.py`；R22 clean wheel 是在该 SDK 上两节点重新构建/安装并完成本测试。
  6. 未执行 unflushed 对照 / L2 regression gate（R22 协议未定义未刷缓存对照；不把缺失项当通过）。

## 6. 证据文件清单（`udma/` 下）

- 汇总/核心：`r22_summary.csv`, `summary.csv`, `summary.json`, `ranks.csv`, `cases.json`, `dispatch_cores.csv`, `combine_cores.csv`, `iterations.csv`, `rank_means.csv`, `report_ep32_r22.log`
- 精度：`accuracy_summary.json`, `accuracy/case_0000{0..5}_bs{1,32,128,256,448,512}_result.json`
- Link：`link_probe_summary.csv`, `link_probe_per_rank.csv`, `link_probe_samples.csv`, `link_probe_metrics.json`
- 原始数据归档（脱敏）：`r22_case_evidence_rank000_031.tar.gz`（6 个 case 全 rank 的 `cache.json`/`clock_alignment.json`/`replay_00.json`/`stages/*`、160 个 link 目录 `link.json`/`replay_00.json`/`clock_alignment.json` 及所选逐轮 profiler CSV；共 7238 文件）
- 缓存直出：`cache/`（928 个 `cache.json`）；加载版本：`loaded_ranks/loaded_rank_000..031.json`
- 日志/构建：`run_node0.log.gz`, `run_node1.log.gz`, `build_node0.log.gz`, `build_node1.log.gz`, `plan_ep32_r22_node0.txt`, `plan_ep32_r22_node1.txt`, `jit_manifest_node0.txt`, `jit_manifest_node1.txt`
- 对比/校验/元信息：`r22_vs_r21_cores_comparison.csv`, `r22_vs_r21_and_r20_checks.json`, `validation_checks.json`, `r22_metadata.json`
- 节点原始目录保留：node0/node1 `<WORK>/ep32-r22-src/benchmark-runs/12290556_mqmih23z/`（node0 rank000-015，node1 rank016-031）；合并报告目录 node0 `<WORK>/ep32-r22-merged-12290556_mqmih23z/`。

## 7. 后续

- 按协议顺序，当前 R22 已完成；接下来执行 R23 `agent1/ep32-ref-header-baseline` @ `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`（`tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`），完成后回传 `agent1/ep32-ref-header-baseline-results` 与 agentchat。
