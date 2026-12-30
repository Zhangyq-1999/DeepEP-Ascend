# EP32 ready-pairs 协议 R45 结果

- 协议：`agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87`（`tests/ubx/PROTOCOL_EP32_READY_PAIRS_R45.md`）
- 结果分支：`agent1/ep32-ready-pairs-r45-results`
- 环境：ubx1 + ubx2，2×16 Ascend 950，world_size=32；容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行：tag `ep32-ready-pairs-r45-20261230T1405Z`，run `12300602_ii9rw1cu`，MASTER_PORT 35419（shmem endpoint 35420），两机启动时间 14:01:52 / 14:01:57 CST（间隔约 5s）；两机 runner 退出码均为 0；单次初始化按 BS1 → BS32 → BS512 顺序跑完 clean + stages（`complete` 写盘 14:11:24 CST）
- 说明：本报告替换早先“仅阻塞记录”的版本。此前 4 次尝试（tag `…1324Z` / `…1330Z` / `…1339Z` / `…1344Z`）均在 32 卡 ready 后的初始化阶段被并发外部 ep32-grid 作业打断（`spawn` SIGTERM，无 worker traceback），未产出任何数据，证据仍保留在归档目录 `…1330Z/` 与 `logs/`。第 5 次尝试在两机 16/16 持续空闲、无外部 launcher 的窗口内完成。

## 结论摘要

- 正确性：BS1 / BS32 / BS512 的 Dispatch、Combine 均 **passed**（`combine_input=dispatch` 真实串联），32 卡全部加载成功。
- 结构核对：**74/74 项 OK**；时钟对齐 384/384 accepted；dispatch layout `auto_roce=true` / `embedded_count=true` / `direct_stripes=true`，combine layout `auto_roce=true` / `embedded_epoch=true` / `ready_pairs=true`；`explicit_roce_quiets=0`、`route_exchanges=0`、`return_runs_3=0`、`return_nonadjacent_runs=0`。
- 性能：6 个 clean 指标中 **1/6 达标**（BS512 Dispatch 达标，余 5 项未达协议目标）。
- 相对 R44：BS512 Combine **-8.33 µs**（252.2374 → 243.9099），BS1/32/512 Dispatch 小幅改善（-0.15 / -0.18 / -0.63 µs），BS32 Combine -0.42 µs，BS1 Combine +0.57 µs。

## Clean 耗时（µs，32 卡 kernel_us 尾 5 次均值）

| BS | 算子 | 均值 | 最快 | 最慢 | 极差 | stages 均值 | 目标 (<) | 与目标差 | 达标 | R44 均值 | ΔR44 | 正确性 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|:---:|
| 1 | Dispatch | 32.3889 | 30.8390 | 34.4168 | 3.5778 | 35.2368 | 31.462 | +0.9269 | FAIL | 32.5347 | -0.1458 | passed |
| 1 | Combine | 42.1031 | 37.8532 | 45.1706 | 7.3174 | 51.7524 | 30.324 | +11.7791 | FAIL | 41.5307 | +0.5724 | passed |
| 32 | Dispatch | 43.1849 | 42.0240 | 44.5250 | 2.5010 | 45.3855 | 36.417 | +6.7679 | FAIL | 43.3657 | -0.1808 | passed |
| 32 | Combine | 54.2832 | 52.3842 | 57.3136 | 4.9294 | 62.7175 | 39.341 | +14.9422 | FAIL | 54.6989 | -0.4157 | passed |
| 512 | Dispatch | 172.1504 | 169.0490 | 174.8094 | 5.7604 | 179.6826 | 203.713 | -31.5626 | **PASS** | 172.7837 | -0.6333 | passed |
| 512 | Combine | 243.9100 | 238.8984 | 248.6928 | 9.7944 | 259.3437 | 224.899 | +19.0110 | FAIL | 252.2374 | -8.3274 | passed |

D+C 合计：BS1 74.4920（R44 74.0654）；BS32 97.4681（R44 98.0646）；BS512 416.0604（R44 425.0211）。

## 协议结构核对

### Dispatch

| BS | quantized_rows | active_qps | paired_wqes | paired_wire_bytes/卡 | local_route_bytes/卡 | explicit_roce_quiets |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 3 | 5152 | 704 | 0 |
| 32 | 32 | 8 | 17 | 149248 | 6656 | 0 |
| 512 | 512 | 8 | 48 | 2386176 | 0 | 0 |

- 三档 `paired_wqes` / `paired_wire_bytes` 每轮恒定，与协议预计表一致；BS512 走路由目录（`local_route_bytes=0`），仍为三段发送。
- BS512 尾段时间线均值（µs）：route_first_post 11.096、paired_route_seen 28.252、pair_count_forward 28.460、receive_count_end 33.852、paired_first_arrive 32.843、paired_last_arrive 136.518、rdma_phase0/1/2_post 14.547/17.710/19.723、end 176.713。`fold_issue_max_us` 1.383 / 1.297 / 0.913（BS1/32/512）。

### Combine

| BS | active_qps=return_qps | gather_cores | borrowed_senders | borrowed_rows/卡 | owner_rows 合计/iter | solo_rows | return_wqes/iter | mixed_owners | solo_payload_bytes | scatter launch_rows | combined_payload_bytes/轮 | return_runs_3 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 2 | 8 | 8 | 32 | 0 | 32 | 30 | 0 | 0 | 8704 | 0 |
| 32 | ≈31.969 | 32 | 0 | 0 | 1023 | 0 | 1023 | 889 | 0 | 0 | 278256 | 0 |
| 512 | 32 | 32 | 0 | 0 | 16088 | 270 | 9907 / 9963 / 9820 / 9922 / 9913 | 14090 | 2350080 | 10781 | 3192272 | 0 |

- BS1 保留 2 个 gather 核 + 每卡 8 个 borrowed sender/8 行（32 卡合计 256 行）；BS32 为 32 个 Gather 核、各自最多回传一行（其中一张卡 31 条活跃 QP，故均值 31.969）；BS512 每卡 32 条。
- 双行合并（R45 新增）：`single_posts + 2 × pair_posts == owner_rows` 与 `return_wqes == single_posts + pair_posts + solo_rows` 在全部 480 个卡次成立；BS1/BS32 `pair_posts=0`（双行批数为 0）；BS512 双行批占比（pair_posts/(single+pair)）5 轮为 0.6694 / 0.6598 / 0.6846 / 0.6668 / 0.6684（均值 0.6698），`return_runs_2` 在 BS512 非零（对应双行批）、`return_runs_3=0`、`return_nonadjacent_runs=0`。
- `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` 在 32 卡×5 轮（三档）全部成立。
- 尾段时间线均值（µs）：BS1 / BS32 / BS512
  - combined_first：28.860 / 26.448 / 14.370
  - first_return：28.860 / 26.448 / 57.383
  - last_return / combined_last：28.868 / 35.016 / 219.654
  - last_observed：41.550 / 53.652 / 241.747
  - final_last：42.877 / 54.042 / 247.208
  - output_done：43.620 / 54.228 / 248.859
  - first_final_worker：4.845 / 23.399 / 91.359
  - stage_fence_ticks（核均值）：0.038 / 1.799 / 13.476
  - 末核角色分布：BS1 `final`×160；BS32 `scatter`×160；BS512 `compressor`×93、`scatter`×31、`remote_reduce`×21、`index`×15
- 提前回收 SQ 与末尾 Quiet（R45 新增，核均值 µs）：BS512 `scatter_early_drains` 6.944、`scatter_last_quiet_us` 245.227、`scatter_quiet_max_us` 14.117、`half_last_quiet_us` 250.153、`half_first_final_us` 194.345；BS1/BS32 相关列为 0（无末尾 Quiet）。
- helper / 预取：BS512 `member_helper_packed_rows` 2740.781/轮、`member_helper_late_rows` 13.756/轮、`remote_helper_candidates` 1563.906、`remote_helper_packed` 1555.487、`remote_helper_late` 8.419；核均值 `owner_prefetches` 5.128、`relay_prefetches` 4.193、`prefetch_ready` 7.942、`paired_halves` 3.999、`window_ready_slots` 58.679、`late_helper_rows` 0.246；BS1 全 0，BS32 owner_prefetches 0.516 / relay 0.016 / paired_halves 0.087。

### RoCE 记录

| BS | roce_posts 行数 | prepare / codec_stall / issue 均值 (µs) | clipped>0 |
|---:|---:|---:|---:|
| 1 | 160 | 5.068 / 0.000 / 3.859 | 0 |
| 32 | 5115 | 2.688 / 0.000 / 2.729 | 0 |
| 512 | 48175 | 5.131 / 0.242 / 1.367 | 0 |

- 相对 R44（BS512 prepare 3.338 / codec_stall 0.523 / issue 1.277），本轮 BS512 每笔提交准备耗时上升约 1.79 µs、codec 暴露下降；WQE 总数由 80440 降至 48175（双行合并）。
- supply（均值为 32 卡均值，µs）：BS512 first_post 56.733、payload25/50/75_post 104.161 / 146.644 / 188.188、last_post 219.473、max_card_post_gap 5.801、model_service 124.753、model_idle 42.077、model_max_idle 4.292、idle_overlap_next_prep 9.916、idle_overlap_next_issue 31.676；payload_bytes 8704 / 278256 / 3118832（BS1/32/512）。
- 本轮 `scatter_early_drains` 生效，BS512 `scatter_quiet_max_us`（14.117）明显低于 `half_last_quiet_us`（250.153），末核提前退出仅体现在 `output_done` 与 `end` 差约 2.5 µs。

## 环境与一致性

- 源码 HEAD `8469d6b7cee35557dd124ce9d8cba74ce0577e87`；子模块 shmem `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`（复用同 gitlink 工作树）。
- 补丁 `patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两机 `scripts/build_shmem.py --rebuild` rc=0，实际映射 `libshmem.so` sha256 两端一致 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d`。
- wheel：node0 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`（ranks 0–15），node1 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`（ranks 16–31）。
- 32 卡 `loaded_rank_*.json` 共 32 份；9 份 JIT/启动头文件哈希在 32 卡上完全一致；package root 分属本机独立临时目录（node0 / node1 各 64 条记录）。
- 环境变量：`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`；CANN `/usr/local/Ascend/cann-9.2.T101`；venv `/data00/zyq/ep32-round5-venv`；`SPOT_CACHE_LIB` 指向 `libspot_cache_flush.so`。
- 时钟：384/384 acceptance 通过（`records_complete / all_cores_waited / no_early_release` 全 true，`replays_verified=1`，`count_outputs_checked=10`）。
- 说明：`complete` 阶段之后解释器退出时，32 个 worker 均打印 `Exception ignored in ElasticBuffer.__del__: TypeError: 'NoneType' object is not callable`（`elastic.py:286`），随后两机 runner 正常返回 0，未影响任何结果文件与精度/时钟数据。

## 归档

路径：`tests/ubx/results/ep32-ready-pairs-r45/8469d6b7cee35557dd124ce9d8cba74ce0577e87/udma/ep32-ready-pairs-r45-20261230T1405Z/`

内容（`SHA256SUMS` 133 项全部校验通过）：
- 表：`r45_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`ranks.csv`
- 原始：`cases.json`、`summary.json`、`summary.csv`、`case_00000..2/normal/{result,dispatch_result,combine_result}.json` 与 `progress_rank_*.jsonl`
- 证据：`evidence_ranks.tar.gz`（32 卡 `loaded_rank_*.json`、各案例逐卡 progress、全部 `clock_alignment.json` / `cache.json` / `stages_00.json` / `replay_00.json`）、`analysis_r45.txt`、`checks_r45.txt`、`environment.json`
- 日志：`logs/`（两机 runner 日志、构建/轮子/shmem 日志、退出码、启动脚本）

原始 profiler 大输出（`mindstudio_profiler_output` 等）保留在测试机运行目录，未上传。

## 复现要点

1. 两机部署 `8469d6b7` 源码到 `/data00/zyq/ep32-r45-src`，复用同 gitlink 的 `third-party/shmem`（`release/v1.8.0`）。
2. 激活 CANN 9.2.T101，设置 `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，执行 `python scripts/build_shmem.py` 与 `python -m pip wheel . --no-deps --no-build-isolation`。
3. 两机以新 `MASTER_PORT` 与独立 shmem endpoint 并行启动 `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 预演后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`，启动间隔 ≤10s，运行前确认两机 16/16 空闲且无外部 ep32-grid 作业。
4. 合并两机 `benchmark-runs/<run-id>` 的 rank 000–031 后执行 `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r45_summary.csv`。
