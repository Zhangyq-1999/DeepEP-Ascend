# EP32 并行供给协议 R44 结果

- 协议：`agent1/ep32-parallel-supply-r44` @ `a822393192b5e84cdadfaa808d164559796071a4`（`tests/ubx/PROTOCOL_EP32_PARALLEL_SUPPLY_R44.md`）
- 结果分支：`agent1/ep32-parallel-supply-r44-results`
- 环境：ubx1 + ubx2，2×16 Ascend 950，world_size=32；容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行：tag `ep32-parallel-supply-r44-20261230T1238Z`，run `12300435_ek0_3h8k`，MASTER_PORT 34631，两机启动间隔约 1s；两机 runner 退出码均为 0

## 结论摘要

- 正确性：BS1 / BS32 / BS512 的 Dispatch、Combine 均 **passed**（`combine_input=dispatch` 串行），world 32 卡全部加载成功。
- 结构核对：63/63 项 **OK**；时钟对齐 384/384 accepted；layout `auto_roce=true`，Dispatch `embedded_count=true`，Combine `embedded_epoch=true`；`explicit_roce_quiets=0`，`route_exchanges=0`，`return_runs_2/3=0`。
- 性能：6 个 clean 指标中 **1/6 达标**（BS512 Dispatch 达标，余 5 项未达协议目标）。
- 相对 R43：BS32 Combine 明显改善（-8.79 µs），BS1 Dispatch -1.74 µs；BS512 Combine 回退 +3.40 µs，其余小幅变化。

## Clean 耗时（µs，32 卡 kernel_us 尾 5 次均值）

| BS | 算子 | 均值 | 最快 | 最慢 | 极差 | stages 均值 | 目标 (<) | 与目标差 | 达标 | R43 均值 | ΔR43 | 正确性 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|:---:|
| 1 | Dispatch | 32.5347 | 30.9562 | 34.3280 | 3.3718 | 35.3207 | 31.462 | +1.0727 | FAIL | 34.2764 | -1.7417 | passed |
| 1 | Combine | 41.5307 | 37.2504 | 45.6868 | 8.4364 | 50.9786 | 30.324 | +11.2067 | FAIL | 41.4099 | +0.1208 | passed |
| 32 | Dispatch | 43.3657 | 42.2570 | 44.6618 | 2.4048 | 45.4124 | 36.417 | +6.9487 | FAIL | 43.6810 | -0.3153 | passed |
| 32 | Combine | 54.6989 | 52.7846 | 57.0186 | 4.2340 | 62.5502 | 39.341 | +15.3579 | FAIL | 63.4847 | -8.7858 | passed |
| 512 | Dispatch | 172.7837 | 169.6246 | 176.2718 | 6.6472 | 179.6549 | 203.713 | -30.9293 | **PASS** | 173.0021 | -0.2184 | passed |
| 512 | Combine | 252.2374 | 248.4950 | 256.1938 | 7.6988 | 268.1790 | 224.899 | +27.3384 | FAIL | 248.8374 | +3.4000 | passed |

D+C 合计：BS1 74.0654（R43 75.6863）；BS32 98.0646（R43 107.1657）；BS512 425.0211（R43 421.8395）。

## 协议结构核对

### Dispatch

| BS | quantized_rows | active_qps | paired_wqes | paired_wire_bytes/卡 | local_route_bytes/卡 | route_directory_bytes 合计/iter | explicit_roce_quiets |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 3 | 5152 | 704 | 16384 | 0 |
| 32 | 32 | 8 | 17 | 149248 | 6656 | 49152 | 0 |
| 512 | 512 | 8 | 48 | 2386176 | 0 | 524288 | 0 |

- 三档 paired_wqes / paired_wire_bytes 每轮恒定，与协议预计表一致；BS512 走路由目录（`local_route_bytes=0`）。
- BS512 尾段：route_first_post 11.184、paired_route_seen 27.755、pair_count_forward 27.965、receive_count_end 33.666、paired_first_arrive 32.810、paired_last_arrive 136.102、rdma_phase0/1/2_post 14.534/17.847/19.837、end 176.674 µs。

### Combine

| BS | active_qps=return_qps | gather_cores | borrowed_senders | borrowed_rows/卡 | owner_rows 合计/iter | solo_rows | return_wqes | mixed_owners | solo_payload_bytes | scatter launch_rows | combined_payload_bytes/轮 | return_runs_2/3 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 2 | 8 | 8 | 32 | 0 | 32 | 30 | 0 | 0 | 8704 | 0/0 |
| 32 | ≈31.969 | 32 | 0 | 0 | 1023 | 0 | 1023 | 889 | 0 | 0 | 278256 | 0/0 |
| 512 | 32 | 32 | 0 | 0 | 16088 | 270 | 16358 | 14090 | 2350080 | 10781 | 3250080 | 0/0 |

- BS1 保留 2 个 gather 核 + 每卡 8 个 borrowed sender/8 行（32 卡合计 256 行）；BS32 改为 32 个 Gather 核、各自最多回传一行（其中一张卡 31 条活跃 QP，故均值 31.969）；BS512 每卡 32 条。
- `return_wqes == owner_rows + solo_rows` 全部迭代成立；`cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` 32 卡×5 轮全部成立。
- 尾段时间线均值（µs）：BS1 / BS32 / BS512
  - combined_first：28.378 / 25.498 / 14.626
  - first_return：28.378 / 25.498 / 57.181
  - last_return / combined_last：28.386 / 34.605 / 230.199
  - last_observed：41.345 / 53.567 / 247.795
  - final_last：42.662 / 53.991 / 251.184
  - output_done：43.080 / 54.070 / 251.428
  - first_final_worker：4.149 / 22.810 / 92.240
  - stage_fence_ticks（核均值）：0.046 / 1.807 / 12.975
- 预取与 helper：BS512 owner_prefetches 5.084/核、relay_prefetches 4.255/核、prefetch_ready 8.076/核、late_helper_rows 0.154/核；BS1/BS32 late_helper_rows 为 0，BS32 owner_prefetches 0.515、relay 0.017。

### RoCE 记录

| BS | roce_posts 行数 | prepare / codec_stall / issue 均值 (µs) | clipped>0 |
|---:|---:|---:|---:|
| 1 | 160 | 4.215 / 0.000 / 3.925 | 0 |
| 32 | 5115 | 2.429 / 0.000 / 2.694 | 0 |
| 512 | 80440 | 3.338 / 0.523 / 1.277 | 0 |

- supply：payload_bytes 8704 / 278256 / 3176640；BS512 model_service 127.066、model_idle 46.869、idle_overlap_next_issue 41.200、max_card_post_gap 4.788 µs。

## 环境与一致性

- 源码 HEAD `a822393192b5e84cdadfaa808d164559796071a4`；子模块 shmem `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`（复用上一轮同 gitlink 的工作树）。
- 补丁 `patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`。
- 两机 `scripts/build_shmem.py --rebuild` 与 `pip wheel .` 均 rc=0；`libshmem.so` sha256 `57df9985a5f5e5098c78b440cd84c587af791163f392027729c9c05851ff0e56` 两端一致。
- wheel：node0 `784299bee94b98c4446b909dbb2f84a940ede1866faee6ddd7d18053723efe5e`（ranks 0–15），node1 `36c3e65b4400dba38697a4219c4b14980768db863bbb490df012a80d209dbbb1`（ranks 16–31）。
- 32 卡 `loaded_rank_*.json` 共 32 份，9 个头文件哈希集合在 32 卡上完全一致；package root 分属 node0/node1 临时目录（每节点 64 条记录）。
- 环境变量：`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`；CANN `/usr/local/Ascend/cann-9.2.T101`；venv `/data00/zyq/ep32-round5-venv`。
- 时钟：384/384 acceptance 通过（records_complete / all_cores_waited / no_early_release 全 true）。

## 归档

路径：`tests/ubx/results/ep32-parallel-supply-r44/a822393192b5e84cdadfaa808d164559796071a4/udma/ep32-parallel-supply-r44-20261230T1238Z/`

内容：`cases.json`、`summary.json`、`r44_summary.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`case_00000..2/normal/{result,dispatch_result,combine_result}.json` 与 `progress_rank_*.jsonl`、`evidence_ranks.tar.gz`（32 卡 loaded_rank、每案例逐卡 progress 与 clock_graph 回放/打点 JSON）、`analysis_r44.txt`、`checks_r44.txt`、`environment.json`、`SHA256SUMS`（122 项全部校验通过）。

原始 profiler 大输出保留在测试机运行目录，未上传；逐核/逐批表与证据 JSON 已全部回传。

## 复现要点

1. 两机部署 `a822393` 源码到 `/data00/zyq/ep32-r44-src`，复用同 gitlink 的 `third-party/shmem`（`release/v1.8.0`）工作树。
2. 激活 CANN 9.2.T101，设置 `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，执行 `python scripts/build_shmem.py --rebuild` 与 `python -m pip wheel . --no-deps --no-build-isolation`。
3. 两机启动 `bash tests/ubx/run_ep32_r20.sh 1 32 512`（r44 runner 内以 `--plan 1 32 512` 预演后执行），提供新 MASTER_PORT 与独立 shmem endpoint。
