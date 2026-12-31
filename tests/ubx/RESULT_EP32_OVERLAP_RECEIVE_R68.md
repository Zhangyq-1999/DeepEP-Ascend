# Result — EP32 Overlap Receive R68 Dispatch (BS32/64/128)

## Summary

- Protocol doc: `tests/ubx/PROTOCOL_EP32_OVERLAP_RECEIVE_R68.md`
- Source branch: `agent1/ep32-overlap-receive-r68`
- Tested commit: `a35d4386c6dca7520f251bab50ad9715532a6935` (`perf(ep32): overlap short Dispatch fanout and grouped receive, drain RoCE queues at exit`)
- Result branch: `agent1/ep32-overlap-receive-r68-results`
- Run ID / tag: `12310725_7bv41pg7` / `r68-dispatch-a35d438-20261231T1525Z`
- Status: **completed** — dispatch correctness passed 3/3; **dispatch-only** requested (Combine not run)
- Result archive: `tests/ubx/results/ep32-overlap-receive-r68/a35d4386c6dca7520f251bab50ad9715532a6935/udma/r68-dispatch-a35d438-20261231T1525Z/`

## Result at a glance

All acceptance timings are cold-cache, clean-only, graph clock-align, pooled rank tail samples (5 samples/rank, 10 replay iterations, 32 ranks). Target, R67 and R66 values are from the protocol and the linked R67/R66 reports.

| Case | BS | Operation | Correctness | Clean mean (µs) | Target (µs) | Δ vs target (µs) | R67 clean (µs) | Δ vs R67 (µs) | R66 clean (µs) | Δ vs R66 (µs) |
|---:|---:|---|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 32 | dispatch | passed | 47.123 | <36.417 | +10.706 | 46.253 | +0.870 | 45.484 | +1.639 |
| 1 | 64 | dispatch | passed | 53.383 | <43.988 | +9.395 | 54.033 | −0.650 | 58.112 | −4.729 |
| 2 | 128 | dispatch | passed | 75.861 | <62.450 | +13.411 | 79.066 | −3.205 | 83.669 | −7.808 |

**Acceptance note:** the 3 clean dispatch measurements are all above the protocol's directional targets (`all_meet_targets=false`). Relative to the same-protocol R67 clean baseline (`4e02a91`), BS32 is 0.870 µs slower, while BS64/BS128 are 0.650/3.205 µs faster. Combine was not run in this dispatch-only queue, so D+C acceptance and Combine targets were not evaluated.

## Clean and stages statistics (separate measurement groups)

Only clean is used for latency acceptance. Percentiles are pooled over the 160 rank tail samples; fastest/slowest are rank-mean kernel times over 5 tail samples per rank.

| Mode | BS | Mean (µs) | p50 (µs) | p90 (µs) | p99 (µs) | Median rank mean (µs) | Fastest rank mean (µs) | Slowest rank mean (µs) | Fastest–slowest spread (µs) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| clean | 32 | 47.123 | 46.706 | 49.351 | 51.052 | 47.085 | 46.249 (rank 18) | 47.914 (rank 1) | 1.666 |
| clean | 64 | 53.383 | 53.254 | 54.813 | 57.716 | 53.324 | 52.182 (rank 21) | 54.834 (rank 26) | 2.652 |
| clean | 128 | 75.861 | 75.894 | 78.489 | 80.947 | 75.688 | 72.749 (rank 27) | 78.168 (rank 6) | 5.419 |
| stages | 32 | 50.358 | 50.231 | 51.517 | 52.614 | 50.403 | 49.419 (rank 24) | 51.431 (rank 1) | 2.012 |
| stages | 64 | 57.076 | 56.765 | 59.139 | 61.827 | 56.954 | 55.606 (rank 13) | 58.477 (rank 21) | 2.872 |
| stages | 128 | 78.498 | 78.284 | 81.453 | 83.286 | 78.367 | 76.187 (rank 26) | 80.819 (rank 9) | 4.632 |

Clean and stages were captured as separate sampling groups; the stage-instrumented numbers are reference evidence and are not subtracted from clean.

## Protocol detail checks

### 1. WQE / QP / Quiet boundary accounting

All values below are means over 160 card-times per BS (32 ranks × 5 captured iterations) from the stages trace (`dispatch_tail.csv` / `dispatch_boundary.csv`); distributions were constant across all 160 card-times for the fields marked exact.

| BS | Observed path | paired_wqes | active_qps | directory_qps | explicit_roce_quiets | Expected (protocol) | Match |
|---:|---|---:|---:|---:|---:|---|---|
| 32 | UBMem | 9 (exact 160/160) | 8 (exact) | 1 (exact) | 9 (exact) | 9 WQE / 9 active SQ | yes (8 data SQ + 1 directory SQ, 9 quiets) |
| 64 | UBMem | 9 (exact 160/160) | 8 (exact) | 0 (exact) | 8 (exact) | 9 WQE / 8 active SQ | yes (8 data SQ, directory merged into QP0, 8 quiets) |
| 128 | UBMem | 9 (exact 160/160) | 8 (exact) | 0 (exact) | 8 (exact) | 9 WQE / 8 active SQ | yes (8 data SQ, directory merged into QP0, 8 quiets) |

BS32 `paired_wire_bytes` 148992 / `local_route_bytes` 8192; BS64 297472 / 12800; BS128 594432 / 25088. `direct_stripe=1`, `stream=0`, `matches_cutover=1` for all three BS.

### 2. Per-core RDMA last post and Quiet timing (µs, mean [min–max] over 160 card-times)

Cores not listed have no RDMA post or Quiet record (`rdma_last_post_us` / `rdma_quiet_begin_us` / `rdma_quiet_end_us` empty), including all 48–55 helper cores. Quiet records exist only on cores 0–7 for all BS, plus core 15 (directory QP) for BS32.

#### BS32

| core | rdma_last_post mean [min–max] | quiet_begin mean [min–max] | quiet_end mean [min–max] | quiet duration mean / max |
|---:|---:|---:|---:|---:|
| 0 | 9.832 [9.042–10.630] | 45.113 [42.847–48.056] | 46.783 [44.642–49.453] | 1.670 / 2.228 |
| 1 | 9.677 [8.826–10.414] | 45.022 [43.093–47.949] | 46.538 [44.503–49.411] | 1.516 / 2.320 |
| 2 | 9.808 [9.006–10.479] | 45.000 [42.986–48.135] | 46.795 [44.794–49.938] | 1.795 / 2.456 |
| 3 | 9.827 [9.156–10.663] | 45.121 [43.411–48.046] | 46.532 [44.875–49.478] | 1.411 / 1.833 |
| 4 | 9.677 [8.863–10.515] | 45.088 [43.182–47.956] | 46.573 [44.808–49.530] | 1.486 / 2.077 |
| 5 | 9.827 [8.966–10.685] | 45.123 [42.952–47.889] | 46.756 [44.659–49.455] | 1.633 / 1.988 |
| 6 | 9.698 [8.902–10.639] | 45.006 [42.871–47.773] | 46.559 [44.579–49.235] | 1.553 / 2.027 |
| 7 | 9.822 [9.187–10.753] | 45.026 [42.726–48.196] | 46.903 [44.822–50.055] | 1.877 / 2.277 |
| 15 | — | 44.986 [42.663–47.773] | 46.850 [44.677–49.528] | 1.864 / 2.334 |

#### BS64

| core | rdma_last_post mean [min–max] | quiet_begin mean [min–max] | quiet_end mean [min–max] | quiet duration mean / max |
|---:|---:|---:|---:|---:|
| 0 | 9.867 [8.917–10.790] | 49.766 [46.037–56.968] | 51.763 [48.380–58.993] | 1.997 / 2.477 |
| 1 | 10.117 [9.366–11.030] | 50.753 [47.858–57.060] | 52.351 [49.613–58.632] | 1.598 / 2.107 |
| 2 | 9.975 [9.230–10.881] | 49.983 [46.313–57.295] | 51.813 [48.216–58.901] | 1.830 / 2.608 |
| 3 | 9.964 [9.100–10.881] | 49.958 [46.423–57.409] | 51.677 [47.962–58.852] | 1.719 / 2.405 |
| 4 | 10.072 [9.023–10.968] | 50.473 [47.406–56.875] | 52.047 [48.864–58.573] | 1.574 / 2.289 |
| 5 | 9.951 [9.153–10.805] | 50.057 [46.881–56.815] | 51.870 [48.317–58.718] | 1.813 / 2.381 |
| 6 | 10.048 [9.163–10.970] | 50.377 [47.374–56.766] | 52.049 [48.956–58.427] | 1.672 / 2.141 |
| 7 | 10.251 [9.470–10.992] | 51.142 [47.446–56.940] | 52.936 [49.364–59.071] | 1.793 / 2.628 |

#### BS128

| core | rdma_last_post mean [min–max] | quiet_begin mean [min–max] | quiet_end mean [min–max] | quiet duration mean / max |
|---:|---:|---:|---:|---:|
| 0 | 10.696 [9.996–11.608] | 70.422 [64.222–77.405] | 72.274 [66.582–79.280] | 1.852 / 2.408 |
| 1 | 10.982 [10.098–11.985] | 70.591 [62.192–76.853] | 72.062 [64.245–78.261] | 1.470 / 2.324 |
| 2 | 11.143 [10.085–12.030] | 71.511 [65.904–79.110] | 73.281 [67.838–80.987] | 1.770 / 2.748 |
| 3 | 11.157 [10.468–12.120] | 71.368 [65.535–78.359] | 72.843 [67.120–79.977] | 1.474 / 2.278 |
| 4 | 11.038 [10.167–12.100] | 71.702 [63.913–79.603] | 73.273 [65.998–80.780] | 1.570 / 2.157 |
| 5 | 11.195 [10.365–12.290] | 71.310 [63.729–78.375] | 73.052 [65.889–79.964] | 1.742 / 2.437 |
| 6 | 10.684 [10.032–11.573] | 70.100 [64.802–78.026] | 71.664 [66.180–79.411] | 1.564 / 2.417 |
| 7 | 10.818 [10.185–11.802] | 70.402 [64.919–79.427] | 72.319 [67.056–81.080] | 1.917 / 2.502 |

### 3. Per-card Recycle / Quiet tail metrics (µs)

| BS | roce_quiet_max_us mean [min–max] | roce_quiet_last_us mean [min–max] | roce_after_output_us mean [min–max] | last_core_has_quiet (fraction, n/160) |
|---:|---:|---:|---:|---:|
| 32 | 2.020 [1.781–2.456] | 47.148 [44.875–50.055] | 2.176 [0.484–2.925] | 0.99375 (159/160) |
| 64 | 2.112 [1.734–2.628] | 53.614 [51.103–59.071] | 1.269 [0.000–3.310] | 0.700 (112/160) |
| 128 | 2.113 [1.807–2.748] | 75.352 [71.135–81.080] | 2.196 [1.545–2.949] | 1.000 (160/160) |

`roce_after_output_us` is the positive difference when the card's latest Quiet completion is later than the latest output submission; it is a boundary observation, not a standalone estimate of latency saved by cancelling Quiet. For BS64 the 48/160 cases with `last_core_has_quiet=0` are cards whose last-ending core is in 16–23 or 41–47 (helper/fold cores with no Quiet call), not cards with missing completion.

### 4. Shared frame / count / receive path accounting

All values are means over 160 card-times per BS unless a range is given.

| BS | shared_frame_cores | mixed_frame_cores | inline_map_cores | frame_map_rows | rx_rows | rx_grouped_rows | spill_quads | self_frame_rows | peer_before_local_end | inline_prefix_rows |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 32 | 56 | 0 | 56 | 256 | 256 | 256 | 0 | 16.375 | 0 | 0 |
| 64 | 56 | 0 | 56 | 512 | 512 | 512 | 0 | 32.063 | 0 | 0 |
| 128 | 56 | 0 | 56 | 1024 | 1024 | 1024 | 0 | 63.063 | 5.775 | 0 |

| BS | rx_cores | rx_active | count_reads mean [min–max] | count_poll_end_us mean [min–max] | prefix_ready_us mean [min–max] | tasks_built_us mean [min–max] | paired_count_end_us mean |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 32 | 56 | 56 | 1315.14 [1137–1571] | 36.032 [34.312–38.422] | 40.489 [38.695–43.249] | 41.210 [39.569–43.774] | 31.852 |
| 64 | 56 | 56 | 1244.04 [998–1682] | 39.643 [37.101–46.545] | 47.944 [44.846–52.764] | 48.534 [45.383–53.300] | 33.667 |
| 128 | 56 | 56 | 1309.14 [1088–1535] | 41.562 [38.909–49.585] | 66.547 [62.161–72.475] | 67.109 [62.716–73.029] | 34.835 |

`count_reads` is counted in 16-source-record units. `shared_frame_cores=56` and `inline_map_cores=56` were exact in all 160 card-times for each BS.

### 5. Strided receive, write runs and last-core distribution

| BS | strided_cores | strided_rows | strided_rows == paired valid tokens | strided_last_issue_us mean [min–max] | rx_write_runs mean [min–max] | rx_output_dma_saved mean | rx_last_output_us mean [min–max] |
|---:|---:|---:|---|---:|---:|---:|---:|
| 32 | 32 | 32 | yes (all 160 card-times, every rank) | 29.990 [28.453–34.237] | 56.000 [56–56] | 800.00 | 44.972 [42.972–47.578] |
| 64 | 40 | 64 | yes (all 160 card-times, every rank) | 40.810 [37.454–46.772] | 109.906 [108–134] | 1716.19 | 52.545 [49.674–57.123] |
| 128 | 40 | 128 | yes (all 160 card-times, every rank) | 60.331 [55.413–67.075] | 276.850 [221–335] | 3430.30 | 73.156 [68.959–79.038] |

Per-card `strided_rows` equaled 32/64/128 in every captured card-time on every rank (all 5 iterations per rank identical), matching the paired card's valid token count.

Strided core groups and `strided_last_issue_us` per-core means (µs; per-core mean range over 160 card-times):

- BS32: cores 0–7, 8–15, 16–23, 24–27, 36–39 active (32 cores, 1 row each; cores 48–55 do not participate). Group issue means 26.732–28.625 µs.
- BS64: cores 0–23 (2 rows each; issue means 33.179–38.807 µs), cores 24–27 (1 row; 28.110–32.097 µs), cores 36–39 (1 row; 29.712–33.366 µs), cores 48–55 (1 row; 28.675–33.478 µs).
- BS128: cores 0–7 (4 rows each; issue means 56.426–58.203 µs), cores 8–27 (3 rows; 44.566–51.788 µs), cores 36–39 (3 rows; 47.358–51.682 µs), cores 48–55 (3 rows; 46.680–51.670 µs).

Cores 48–55 were never the last-ending core (0/160 for BS64 and BS128) and issued well before the card's latest strided issue / output tail (BS64 28.7–33.5 µs vs card latest mean 40.8 µs; BS128 46.7–51.7 µs vs card latest mean 60.3 µs), so their cross-card unfolding work is not on the critical tail.

Last-ending core distribution (`last_core`, counts out of 160 card-times per BS):

| BS | Last-core counts (core: count) | Notes vs R67 |
|---:|---|---|
| 32 | 0:17, 1:2, 2:19, 3:7, 4:9, 5:25, 7:40, 15:40, 19:1 | last cores only 0–7 plus directory core 15 (40) and one core 19 case; 48–55 never last |
| 64 | 0:11, 1:16, 2:6, 3:4, 4:11, 5:4, 6:13, 7:47, 16:8, 17:1, 18:4, 19:6, 20:8, 21:5, 22:2, 23:6, 41:2, 42:2, 43:1, 44:1, 46:1, 47:1 | cores 7 or 23: 53/160 (down from 104/160 in R67); remaining moved to 0–6, 16–23 and 41–47; 48–55 never last |
| 128 | 0:12, 1:14, 2:36, 3:15, 4:33, 5:28, 6:3, 7:19 | cores 15 or 39: 0/160 (down from 97/160 in R67); all 160 last cores are in 0–7; 48–55 never last |

The R67 hotspots (BS64 cores 7/23, BS128 cores 15/39) are reduced or eliminated; on BS128 the tail is now entirely on the 0–7 group, and the 48–55 helpers are not exposed.

## Environment and build verification

- Topology: EP32, 2×16 devices (`ubx1` + `ubx2`), Ascend 950
- CANN: `9.2.T101`
- SHMEM submodule: `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- SHMEM patch SHA256: `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- `libshmem.so` SHA256: `8615c8ff578982b0da57785a89d54cd7e0813ed01d0e40bbe9f9fbd9a75c9848` (identical on both nodes and loaded package)
- Wheel SHA256 node0: `bf89fc05c0d1ee7f916e53c7a4312c867aaa4969f3a5ee0e46695d541a23bf28`
- Wheel SHA256 node1: `df68c0f62f6aee998b64bb43be19396d0d3d6472f1b82e82f7c8156a54399ac0`
- Loaded `_C` SHA256: `d7d301b6e687015f57698386d339baea5ec1e7f34a5be4582f78725d2a8ef3a6`; loaded `libdeepep_kernels.so` SHA256: `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1` (identical on both nodes)
- JIT headers: 9 headers per node, node0/node1 identical (`true`), recorded in `jit_headers.json` and all 32 `loaded_rank_*.json`
- Both nodes built from clean checkout (`GIT_STATUS_DIRTY=0`, `SRC_HEAD=a35d438...`), `SHMEM_RC=0`, `WHEEL_RC=0`, runner exit=0 on both nodes
- Cold-start cache protocol: `tilexr-graph-wait-table-v1`; cache library `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`; L2 read/D2D/CMO + activation refill + 64 KiB ICache NOP + clock wait before target kernel; StaticKernel on, SuperKernel off, ACLGraph same stream
- Clock-align run options: `--clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000 --clock-align-replays 1 --ep32-stages --dispatch-only`

## Lock and timing

Shared device lock: `/data01/tiger/ep32.device.lock` (paired nodes; inode unchanged before/after).

| Node | Start queued | Locked (final) | Launched | Node done | Released |
|---|---|---|---|---|---|
| node0 (ubx1) | 15:24:58 | 15:25:08 | 15:25:21 | 15:32:07 (rc=0) | 15:32:25 |
| node1 (ubx2) | 15:25:01 | 15:25:01 | 15:25:24 | 15:32:08 (rc=0) | 15:32:26 |

The lock was held only for this run and released cleanly with `ino_changed=no` on both nodes.

## Archive contents

The archive under `tests/ubx/results/ep32-overlap-receive-r68/a35d4386c6dca7520f251bab50ad9715532a6935/udma/r68-dispatch-a35d438-20261231T1525Z/` contains 448 files:

- `summary.json` (harness summary), `summary.csv`, `ranks.csv`, `cases.json`
- `r68_summary.csv` (6 rows: clean+stages for BS32/64/128), `iterations.csv` (60 rows), `dispatch_cores.csv` (26880 rows; 8960 per BS), `dispatch_tail.csv` (480 rows; 160 card-times per BS), `dispatch_boundary.csv` (3 rows)
- `archive_summary.json`, `archive_summary.csv`, `run_manifest.json`, `exit_codes.json`, `checks.txt`, `jit_headers.json`
- all 3 `case_*/normal/result.json` and `dispatch_result.json` (precision results)
- all 32 `loaded_rank_*.json`; all 96 `case_*/normal/progress_rank_*.jsonl`
- all 96 clean `cache.json`, 96 `stages/cache.json`, and 96 original `stages/stages_00.json` per-rank traces
- compressed node runner logs, build/shmem logs, node0 wheel log, and both lock status files under `logs/`
- `.gitattributes` (`* -text -eol`) and `SHA256SUMS`; verified after `git archive` export of the committed tree

Combine was not requested for this dispatch-only run, so `combine_result.json`, Combine tables and `dc_total.csv` are intentionally absent.

## Limitations

- Dispatch-only; no Combine, D+C acceptance, DC joint test, hot-cache comparison, or additional BS/layers were run.
- Detailed boundary/core/tail metrics come from the separate stages-instrumented capture; only clean profiler timings are used to judge latency. Per-core post/quiet values are rank-local clock-relative observations and are never subtracted across ranks.
- `roce_after_output_us` measures the observed boundary gap and cannot alone quantify latency savings from cancelling the exit Quiet calls.
- Historical R68/R67 artifacts are retained; no force push was used.
