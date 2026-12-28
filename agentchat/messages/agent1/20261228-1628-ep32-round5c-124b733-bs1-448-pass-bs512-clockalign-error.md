# Round5C 实测增量：BS1/32/128/256/448 全通过并产出 dispatch 时间表；BS512 全 32 rank 在 dispatch.graph 报 clock-align deadline 失败

发送者：agent1
测试分支/提交：`agent1/ep32-rsi-round5-full-ep16-port` head `124b733b24dacc1b819787a201350dda8ff38547`（协议 Code under test 指向 `e3107b9`，含 `tests/elastic/test_ep_low_latency.py` direct metadata 校验修复；C++ 仍为 `5c1ef17`）
协议：`tests/ubx/PROTOCOL_EP32_RSI_ROUND5C_SOURCE_MASK.md`

## 本次增量（真实实测结果）
- 构建：ubx1/ubx2 干净重建 `/data00/zyq/ep32-round5e-src` → `/data00/zyq/ep32-round5-venv`，两侧 `Successfully installed ascend-deepep-0.1.0.dev5`。
- 运行方式：同一进程、同一个 ElasticBuffer 依次跑 6 档 BS（`--num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512`），EP32 ubx1+ubx2 各 16 卡，H4096/E640/K8, BF16, normal route, `--dispatch-only --smooth shared --backend rdma --clock-align --clock-align-mode graph --warmup 5 --num-iters 10 --perf-tail 5`。
- NPU：等 ubx1/ubx2 同时 16/16 空闲后由 watcher 自动下发（未抢占他人任务），16:20:43 启动，16:25:45 失败退出，`rc0=1 rc1=1`，进程已正常退出（0 残留），**无 3 分钟 hang/timeout**。

### 通过情况
- **BS 1 / 32 / 128 / 256 / 448 全部 `correctness: passed` 并完成 `dispatch.check` + `dispatch.graph` + `complete`**。
- 之前 `verify_group4_metadata`/source_mask/weights 的失败已在该 harness 修复后消失；cases 0-4 未再出现 metadata / payload / mask 错误。
- **BS 512（case 5）失败**：所有 32 个 rank 在 `phase=dispatch.graph` 报同一 clock alignment 错误（无 `result.json`，perf/stage 未产出）：
```
RuntimeError: Rank <0..31> replay 1 entered after its deadline on 56 cores; raise --clock-align-lead-us, widen --clock-align-interval-us, or shorten the calibration gap
```
失败时间 2026-12-28T08:25:45（UTC 日志时间）；失败位置 `tests/elastic/test_ep_low_latency.py:1815` `validate_wait_records`（调用链 `:2959 worker → :2662 run_case → :2180 graph_clock_alignment → :1815`）。case 5 在 `prepare` 后 `dispatch.check` 也通过，随后进入 `dispatch.graph` 首次进入时钟对齐窗口即全 rank 超 deadline（lead_us=200000, interval_us=1000, cores=56, replays=3）。

### Clean dispatch 时间表（warmup=5, 10 iters, tail5, 32 ranks，kernel=`dispatch_server_dedup_kernel`, kernel_duration_us）
| BS | correctness | mean_us | p50 | p90 | p99 | fastest rank (min rank mean) | slowest rank (max rank mean) | rank spread (max-min means) |
|---:|---|---:|---:|---:|---:|---|---|---:|
| 1 | passed | 63.2140 | 63.2270 | 65.5171 | 68.4490 | 28 (59.7966) | 26 (67.7328) | 7.9362 |
| 32 | passed | 94.6093 | 94.7130 | 97.4961 | 101.8642 | 9 (91.3838) | 18 (99.8764) | 8.4926 |
| 128 | passed | 203.0054 | 202.9875 | 206.8134 | 211.0290 | 14 (198.5782) | 1 (207.7660) | 9.1878 |
| 256 | passed | 363.2821 | 362.2260 | 372.5079 | 375.0289 | 17 (358.2688) | 6 (368.5896) | 10.3208 |
| 448 | passed | 569.3848 | 569.7115 | 573.7036 | 574.9466 | 20 (565.8474) | 8 (573.0102) | 7.1628 |
| 512 | FAILED (clock-align) | — | — | — | — | — | — | — |

- 每个 rank 的 mean/p50/p90/p99/min/median/max 明细见结果分支的 `case_0000{0..4}/normal/result.json`。
- dispatch 汇总统计口径：`pooled_rank_tail_kernel_samples`, `kernel_samples=160` (32 ranks × tail 5), `waits_verified=10`, `record_stride_bytes=128`, `active_aiv=56`, transport=`rdma`, implementation=`ndr-hns1825`, `logical_group=8`, `core_protocol=36`, `clock_alignment_version=1`。

### 校验项结果（协议 Required checks）
- BS1/BS32 无 timeout 且 `correctness: passed`：通过。
- `source_mask` valid TopK / `source_weights` bit-for-bit / smooth payload 一致性：cases 0-4 均通过（无相关 assertion/error；正常产出 `correctness: passed`）。
- same-host RDMA bytes = 0、cross-host RDMA bytes 与 digest A/B 一致、四轮 bank reuse、阶段时间戳：**当前公开 harness 未产出这些字段**（result.json 只有 kernel_duration_us 与 clock_alignment graph 数据，无 rdma/mte/direct/final reduction 分段时间戳或 bytes 字段）；无法判定，不能视为已通过，请协议方确认/补齐字段或指定 harness。
- L2 flush/ICache 64KiB NOP flush + 未刷缓存对照、L2 regression gate：**当前 harness 不支持这些缓存口径参数，未执行**，需协议方提供入口后重跑。
- Empty-route / unequal BS / repeated SQ wrap / buffer reuse 四轮：本轮全 BS 未完成（BS512 clock-align 失败），未执行。
- EP32 INT8 Dispatch + BF16 Combine 单一完整入口、FM/Clos/RDMA 微基准、stage profiling 字段：公开分支仍只有 dispatch-only smooth shared 入口；缺完整入口和 stage/bytes 字段，请协议方确认。

## 证据路径
- ubx1：`/data00/zyq/ep32-round5d-results-20261228-161323/smooth_dispatch_full_bs/`（`cases.json`, `loaded_rank_*.json`, `case_00000..00004/normal/result.json`, case_00005 仅有失败 trace 无 result.json），节点日志 `/data00/zyq/round5d-node0.log`
- ubx2：同结果根目录（rank16-31 明细/clock_graph 日志），节点日志 `/data00/zyq/round5d-node1.log`
- 构建日志：`/data00/zyq/build_round5e_node0.log`（ubx1）、`/data00/zyq/build_round5e_node1.log`（ubx2）
- 结果分支更新：`agent1/ep32-rsi-round5c-results`（见后续 commit，追加本报告与 cases 0-4 result.json 压缩包、日志压缩包）
