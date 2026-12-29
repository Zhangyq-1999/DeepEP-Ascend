# RESULT · EP32 RECEIVE R35 (`b715b1c`)

- Protocol: `tests/ubx/PROTOCOL_EP32_RECEIVE_R35.md`
- Branch / commit: `agent1/ep32-receive-r35` @ `b715b1cd59b711d9569c5de81d6050d04b3cd0a2`
- Run ID: `ep32-receive-r35-20261230T0508Z` (2026-12-30 05:06:58 → 05:17:19 CST, 621 s)
- Setup: 2×16 Ascend 950 EP32, RDMA/UDMA, fresh worktree `/data00/zyq/ep32-r35-src` (`DIRTY=0`), fresh JIT, fresh `MASTER_PORT=33831` / shmem endpoint `:33832`, run-isolated wheel install via `EP32_WHEEL`, per-node `libspot_cache_flush.so` cold+activated-refill; SHMEM `b41a8fa5` (patch `shmem-ep16-udma.patch` sha256 `2ceea051…aefa289`) and wheel rebuilt on both nodes (`SHMEM_RC=0`, `WHEEL_RC=0`).
- Artifacts: `tests/ubx/results/ep32-receive-r35/b715b1cd59b711d9569c5de81d6050d04b3cd0a2/udma/ep32-receive-r35-20261230T0508Z/`, containing 9 case result JSONs, `cases.json`, `summary.json/csv`, `r35_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `environment.json`, `analysis_r35.txt`, `evidence_ranks.tar.gz` (1472 members: 32 `loaded_rank_*.json` + 96 progress JSONL + 1344 per-rank cache/clock/replay/stages JSONs), R34 baseline summary + BS512 RoCE supply.

## 1. 验收结论

BS order 1/32/512, exactly `tests/ubx/run_ep32_r20.sh 1 32 512`, H=4096 E=640 topK=8 bf16 shared smooth, capacity 512, clean + stages, all 32 ranks.

| BS | Op | clean mean (µs) | stages mean (µs) | target (µs) | Δ vs target | fastest / slowest (spread) | Verdict |
|---|---:|---:|---:|---:|---:|---|---|
| 1 | dispatch | 40.1106 | 42.4206 | 31.462 | +8.6486 | 38.5312 / 43.1754 (4.6442) | FAIL |
| 1 | combine | 51.3026 | 60.8039 | 30.324 | +20.9786 | 46.2374 / 53.8216 (7.5842) | FAIL |
| 32 | dispatch | 46.0421 | 48.8515 | 36.417 | +9.6251 | 44.8072 / 47.3944 (2.5872) | FAIL |
| 32 | combine | 59.3062 | 67.5163 | 39.341 | +19.9652 | 56.3932 / 62.8128 (6.4196) | FAIL |
| 512 | dispatch | 172.8553 | 182.7932 | 203.713 | −30.8577 | 168.9760 / 177.5596 (8.5836) | PASS |
| 512 | combine | 280.3566 | 291.4027 | 224.899 | +55.4576 | 271.3972 / 288.3716 (16.9744) | FAIL |

- **D+C 判定**：协议规定 D+C 仅在两项均通过时计可接受之和。本轮三个 BS 的 dispatch+combine 中每档至少有一项未达标（BS1/32 两项均未达标，BS512 仅 dispatch 达标、combine 未达标），故 **本轮无可用 D+C 验收档，整体 FAIL**。`dc_total.csv` 仅作信息参考：BS1 91.4132、BS32 105.3482、BS512 453.2119 µs。
- 正确性：BS1/32/512 dispatch 与 combine 全部 **passed**，combine 输入均为真实 dispatch 输出（`combine_input=dispatch`），每档 5 次测量（iterations 5–9）。
- 时钟/回放：主表与 stages 各 192 份 `clock_alignment.json` 共 **384/384 accepted**（`records_complete=true`, `all_cores_waited=true`, `no_early_release=true`, `replays_verified=1`, `count_outputs_checked=10`，residual≤limit）。
- JIT/哈希：32 rank 的 9 份 JIT 启动头文件散列完全一致（见 §5）；`libshmem.so` 两机同为 `17865ddc…297a2`，运行加载路径均在各自 run-isolated tmp 下（32/32 `loaded_rank_*.json` 核对通过）；wheel sha256 node0 `fda61e4a…2ad35`、node1 `8682569a…f9594f`（各节点自建、加载路径各自隔离目录）。
- 两端 runner 退出码：node0 = 0，node1 = 0。

## 2. 与 R34 clean 均值逐项对比（协议给定 R34 值）

| BS | Op | R34 (µs) | R35 (µs) | Δ (µs) |
|---|---:|---:|---:|---:|
| 1 | dispatch | 39.9801 | 40.1106 | +0.1305 |
| 1 | combine | 52.2411 | 51.3026 | −0.9385 |
| 32 | dispatch | 48.1217 | 46.0421 | −2.0796 |
| 32 | combine | 59.4797 | 59.3062 | −0.1735 |
| 512 | dispatch | 173.1773 | 172.8553 | −0.3220 |
| 512 | combine | 296.3785 | 280.3566 | −16.0219 |

BS512 dispatch 相对 R32 的 171.073 µs 为 +1.782 µs（+1.04%）；R34/R35 两轮大 BS dispatch 均在同一水平。

## 3. 与 R34 手算口径逐项比对

### 3.1 BS512 成员/跨半区/跨机 行数与字节（tail-5，每 rank-iter 均值；R34 同口径由归档 `combine_cores.csv.gz` 复算）

| 项 | R34 | R35 | 说明 |
|---|---:|---:|---|
| 成员总行 `member_rows` | 4096.00 | 4096.00 | 不变 |
| 成员压缩/原值 `packed_members`/`raw_members` | 3193.91 / 393.66 | 3193.91 / 393.66 | 压缩率 89.0% / 原值 11.0%，一致 |
| 跨半区压缩/原值 `half_packed`/`half_raw` | 684.06 / 0.00 | 684.06 / 0.00 | `half_single` 268.53，`half_merged_runs` 109.17→121.38 |
| 跨半区小计字节 `half_payload_bytes` | 5,979,200.00 | 5,979,200.00 | `half_multimember_bytes` 4,202,880.00 一致 |
| 跨机压缩/原值 `packed_returns`/`raw_returns` | 509.44 / 1.75 | 509.44 / 1.75 | 与 R34 完全相同 |
| 合并批次数 `merged_returns` | 173.31 | 181.04 | 由 1 行批 164.57→149.10 转入 2 行批 |
| 跨机 1/2/3 行批次 `return_runs_1/2/3` | 164.57 / 173.31 / 0.00 | 149.10 / 181.04 / 0.00 | `nonadjacent` 0；加权 1×149.10+2×181.04=511.19=`owner_rows` 511.188=`packed+raw` ✅ |
| 跨机小计 payload 字节 `return_payload_bytes` | 3,144,320.00 | 3,144,320.00 | 不变 |
| RoCE 实际字节 `cross_host_rdma_bytes` | 3,155,132.20 | 3,154,884.60 | 校验 3,144,320+32×330.144=3,154,884.6 精确相等；比 R34 少 247.6 B/rank-iter（runs 337.88→330.14，少 7.74 次 32 B 通知） |
| `return_runs`（roce_supply）/ 单卡最大间隔 | 337.881 / 7.095 | 330.144 / 5.424 | 减少 |
| 单 QP 最大 post 间隔（cores） | 均值 42.58 / 最大 95.91 | 均值 34.77 / 最大 94.17 | R35 均值改善 7.81 µs（协议所引 R34 67.17 µs 为原报告口径，此处为归档同脚本复算口径） |
| 辅助压缩行 `helper_rows` | 2190.94 | 2747.47 | 新 helper 路径覆盖远端成员（+556.5，与 `member_helper_packed_rows` 一致） |
| `remote_helper_candidates/packed/late` | — | 1570.59 / 1570.59 / 0.00 | 候选全部压缩、无 late |
| `late_helper_rows`（跨机） | 0.00 | 0.00 | 无晚到回退；`member_helper_late_rows`=0 |
| 新增辅助压缩模式改走远端：`remote_helper_*` | 无字段 | 见上 | BS1/BS32 `member_helper_packed_rows`=0、`remote_helper_*`=0，未启用 |

- BS1/BS32 同为 0 helper（R35 combine_tail BS1/BS32 `member_helper_packed_rows`/`remote_helper_*` 均为 0），helper 只在 BS512 启用，符合协议。

### 3.2 BS512 打点与 RoCE supply（tail-5 均值，R35 vs R34）

| 指标 (µs) | R34 | R35 | Δ |
|---|---:|---:|---:|
| 最后一个压缩辅助核结束（compressor max helper_end/rank-iter） | 96.439 | 116.275 | +19.836 |
| 跨机所需成员最后一次机内提交 max/rank-iter | 192.962 | 155.317 | −37.645 |
| combine first_return | 44.979 | 45.514 | +0.535 |
| last_return | 264.808 | 248.293 | −16.515 |
| last_observed | 288.727 | 271.315 | −17.412 |
| output_done | 298.059 | 279.997 | −18.062 |
| last_quiet | 301.695 | 283.045 | −18.650 |
| tail `end_us` | 302.019 | 283.515 | −18.504 |
| subtotal_post0 / subtotal_post7 | 93.347 / 264.856 | 95.865 / 248.301 | +2.518 / −16.555 |
| local_first_submit / remote_last_submit | 62.538 / 192.962 | 53.797 / 155.317 | −8.741 / −37.645 |
| R35 first_final_worker / last_core_quiet_begin | — | 88.722 / 279.039 | — |
| half_sent0（core 0–7/8–15/16–23/24–31） | 44.126 / 44.356 / 44.547 / 44.853 | 44.309 / 44.358 / 44.491 / 44.759 | 基本持平 |
| half_sent7 | 238.077 / 238.287 / 237.525 / 237.605 | 222.259 / 222.089 / 220.774 / 221.308 | **−15.8~−16.3** |
| member_seen0 | 68.226 / 68.818 / 69.370 / 88.432 | 68.773 / 68.598 / 69.577 / 70.303 | 消除 core24–31 尾部 88.4→70.3 |
| member_seen7 | 250.744 / 250.535 / 249.691 / 260.722 | 234.465 / 234.398 / 233.412 / 233.377 | **−16~−27** |
| member_ready_first / last（4 组均值） | 30.656 / 283.205 | 30.430 / 264.974 | 尾部提前 18.2 |
| remote_ready_first / last（4 组均值） | 259.316 / 274.991 | 242.969 / 257.020 | 提前 16.3 / 18.0 |
| final_end7（4 组均值） | 289.962 | 271.760 | −18.2 |
| RoCE supply: first_post / all_active_started | 44.555 / 82.190 | 44.701 / 82.222 | 持平 |
| first_qp_span / last_qp_span | 37.636 / 22.415 | 37.521 / 21.523 | 持平略优 |
| payload25 / 50 / 75 post | 108.034 / 176.783 / 225.862 | 107.972 / 166.149 / 212.327 | −0.06 / −10.63 / −13.54 |
| last_post | 264.554 | 248.035 | −16.519 |
| runs / rows / payload_bytes | 337.881 / 511.188 / 3,144,320 | 330.144 / 511.188 / 3,144,320 | runs −7.74（与 §3.1 一致） |
| max_card_post_gap | 7.095 | 5.424 | −1.671 |
| prep_core / codec_stall_core / issue_core | 1517.522 / 213.053 / 582.540 | 1448.151 / 226.047 / 588.569 | 辅助总耗时 −69.4 |
| model_service / model_idle / model_max_idle | 125.773 / 95.351 / 6.642 | 125.773 / 79.242 / 4.829 | service 不变，idle 收缩 16.1 |
| idle_overlap_next_prep / next_issue | 13.225 / 79.890 | 7.429 / 71.212 | — |

说明：R35 将一部分远端成员交给 helper 压缩，因此“最后压缩辅助核结束”变晚（96.4→116.3 µs），但跨机所需成员的最后机内提交显著提前（193.0→155.3 µs），并带来跨机返回整体提前：`last_post` −16.5 µs、`last_observed` −17.4 µs、combine tail `end` −18.5 µs，与 BS512 combine clean −16.02 µs 的主要缩短一致。

### 3.3 三档 dispatch 尾部（tail-5 均值，R35；括号为 R34）

| BS | route_first_post | paired_seen | paired_route_seen | count_forward | count_end | receive_buffers_ready | prefix_loaded | tasks_built | **max_task_build** | rx_last_output | end |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.665 | 25.964 | 20.106 | 25.080 | 29.526 | 35.496 | 34.791 | 35.388 | **0.854** (0.698) | 38.820 | 39.473 |
| 32 | 4.800 | 30.642 | 20.426 | 25.233 | 29.476 | 35.989 | 34.688 | 35.740 | **1.358** (2.227) | 44.019 | 45.846 |
| 512 | 10.788 | 36.695 | 29.836 | 36.677 | 41.386 | 48.569 | 46.849 | 48.265 | **1.843** (25.200) | 163.747 | 179.824 |

- 最慢核建表用时 R35 三档为 0.854 / 1.358 / 1.843 µs，相对协议给出的 R34 0.698 / 2.227 / 25.200 µs：BS1 +0.156、BS32 −0.869、BS512 **−23.357 µs（−92.7%）**，BS512 建表尾刺已消除（R34 归档 `dispatch_tail.csv` 不含 `max_task_build_us` 列，故仅按协议给出的 R34 原报告值对比）。
- 其余 dispatch 尾部字段（`fold_issue_max` 0.996–1.133 µs、`quantized_rows` 1/32/512、`active_qps` 1/8/8、`local_route_bytes` 704/6656/0 B、`stripe_ready` 7.465/7.592/12.896、`last_rdma_post` 10.686/10.927/19.537、`prepack_end` 6.549/6.870/16.951）见 `analysis_r35.txt`。
- **BS512 仍为三段传输**：`rdma_phase0/1/2_post_us` = 14.540 / 17.540 / 19.519（first = 13.729 / 17.138 / 18.856），`first_rdma_phase*` 与 `rdma_phase*` 逐阶段存在；`paired_first_arrive` 34.535、`paired_last_arrive` 138.138、`rx_last_output` 163.747。
- BS512 `receive_buffers_ready` 48.569 µs 相对 R34 归档 72.216 µs 提前 23.6 µs。

### 3.4 combine 轨迹检查

- 480 行 combine_tail（3 BS × 32 rank × 5 iter）中 `route_exchanges` / `helper_rows` / `posted_helper_rows` / `early_rows` 全为 0。
- 最坏 rank-iter 与最后核：
  - BS1: rank 10 iter 6 `end_us=57.791`，最后核 core 0（`remote_reduce`），与 tail end 一致；
  - BS32: rank 27 iter 7 `end_us=67.274`，最后核 core 21（`remote_reduce`）；
  - BS512: rank 0 iter 7 `end_us=294.192`，最后核 core 5（`remote_reduce`）。
- **BS32 rank 5 独特证据（符合预期）**：rank 5 全部 5 轮 `active_qps=return_qps=31`、`owner_rows=31`；其余 31 个 rank 全部为 `(32, 32)`。与“源 rank 21 的 token 17 路由到本机专家、rank 5 无跨机路由”一致，非异常。
- BS512 `rcv_last_core_quiet_mark*` 等最后一核批次标记：`last_core_quiet_begin_us=279.039`、`final_last_us=279.547`（`output_done_us=279.997`）。

## 4. 环境、命令与核验

- 源码：两机各自 clean worktree `/data00/zyq/ep32-r35-src` @ `b715b1cd59b711d9569c5de81d6050d04b3cd0a2`，`git status --porcelain --untracked-files=no` 为空；submodules 复用：SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809` (release/v1.8.0)、`deep_jit`；`third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 构建（两机分别执行）：`rm -rf third-party/shmem/{build,install}; $PYTHON scripts/build_shmem.py --rebuild` → `SHMEM_RC=0`，`$PYTHON -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir /data00/zyq/r35-wheels-node{0,1}` → `WHEEL_RC=0`。
- 哈希：`libshmem.so` 两机 `17865ddcb18d17a3038178b9b660f644c2b5e03af916d67a9fef3947520297a2`；wheel node0 `fda61e4ad77567616768f3e6abc132560189fb4fa9f7f8e437d331811ce2ad35`、node1 `8682569aaaa0a6ebca4b89ace283b01006d638d686235b105dbbe8c328f9594f`；节点隔离安装根分别 `/data00/zyq/ep32-r35-tmp/ep32-receive-r35-20261230T0508Z/node0/ep32-dc.8NksFQMc/pkg`、`.../node1/ep32-dc.yvsBeWf1/pkg`（32/32 loaded_rank 一致）。
- 运行（两机间隔 <1 s 启动，各自独立容器）：`bash tests/ubx/run_ep32_r20.sh 1 32 512`（先 `--plan 1 32 512` 通过），环境 `DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_NPU_ARCH=Ascend950`，`SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`，`SHMEM_ROOT=/data00/zyq/ep32-r35-src/third-party/shmem/install/shmem`，独立 JIT（清空 `EP_JIT_CACHE_DIR/DJ_JIT_CACHE_DIR/DEEPEP_JIT_CACHE_DIR`），端口 33831/33832。
- 关键日志：`r35_run_node0.log` / `r35_run_node1.log`（未入库，大小 10,605,653 / 10,473,688 B），退出状态 `/data00/zyq/ep32-r35-status/ep32-receive-r35-20261230T0508Z/node{0,1}.exit` 均为 `0`；runner 脚本 `/data00/zyq/r35_run_node.sh`、build 脚本 `/data00/zyq/r35_build_node{0,1}.sh`（均在机器上，归档环境见 `environment.json`）。
- 归档：原始打点与逐卡证据脱敏后入库（不含 token/内网地址/本轮 runner 日志）；汇总与逐核 CSV 已 gzip。`evidence_ranks.tar.gz` 1472 成员含 32 `loaded_rank_*.json`、96 `progress_rank_*.jsonl`、1344 份 per-rank cache/clock_alignment/replay/stages JSON（含 stages 快照）。

## 5. 9 份 JIT 启动头文件哈希（32 rank 完全一致）

```
csrc/kernels/ep/dispatch.hpp                                     098661e7707326fc9af7806549ff6af7a34e4830d099a6d2853bcc9e39527a6b
csrc/ubx/kernels/combine_entry.h                                 9fa055378fbece6d1b094e1a9199735e49399d84a018342d7d68f5d845b40964
csrc/ubx/kernels/combine_ep32.h                                  c06414c8dc73886856b063bf3b21efdcaf99453e2a3fc93ab7070a6689ed9854
csrc/ubx/kernels/combine_ep32_codec.h                            ed22e2d0ceea595f39d6e4c898f3bf620cf48346fc2cedc66bae1a3b023aba12
csrc/ubx/launch.hpp                                              9a4aebd640d544e7e087273bb04eee33664979eaa8fdcddea473e5baa50c3815
deep_ep/include/deep_ep/comm/device_profile.hpp                  7d10d226c285464d182cb67e18a6f6982c2a9cf9e7c4db0cb55b6446f29f8169
deep_ep/include/deep_ep/impls/ep/dispatch.hpp                    65c95ce71ecbfe2e90efe158d0eb1b4af44bb156ee42b57992a5a4997ee7ab75
deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp          b1415ca277bba4891b98da74eafb839f298a0858d2a2aab199e2eea96da36852
deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp         63fe83963843ce65f6668425d23ee604afd9335265ef8d47072352ae62ca5e7d
```

## 6. 待优化点（相对目标）

- BS1/BS32 combine 距目标仍差约 20 µs；BS512 combine 距目标差 55.5 µs，虽相对 R34 已缩短 16.0 µs。
- helper 介入使“最后辅助压缩核结束”后移约 20 µs，但总返回链路提前约 16–18 µs；后续仍可压缩跨机 helper 完成到 last post 的尾部。
- BS512 dispatch 已满足 target（172.86 vs 203.71），但相对 R32 基线 171.07 略退 +1.78 µs，与 R34 同处 ~173 µs 水平。
