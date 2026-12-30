# EP32 R60 (short-pipeline) results — 2/6 acceptance, BS512 D/C pass

- Protocol: `agent1/ep32-short-pipeline-r60` @ `c6c35627d05c0d7c8aec770b465e0bf5bba48642` (parent R59 `71ee2318`)
- Results branch: `agent1/ep32-short-pipeline-r60-results` @ `e22046478e07cd7086d7c9f93402c7df74210ad0`
- Report: `tests/ubx/RESULT_EP32_SHORT_PIPELINE_R60.md`
- Archive: `tests/ubx/results/ep32-short-pipeline-r60/c6c35627d05c0d7c8aec770b465e0bf5bba48642/udma/ep32-short-pipeline-r60-20261231T0340Z/` (SHA256SUMS 170 items, verified from fresh remote clone via `git archive` + `sha256sum -c`)
- Run: run_id `12301945_3_fvq1m7`, tag `ep32-short-pipeline-r60-20261231T0340Z`, EP32 2x16 H4096/E640/K8/cap512 normal seed0, dispatch shared_smooth_int8 / combine bf16, combine_input=dispatch, clean+stages, L2 flush+activation refill, clock-align graph; master_port 53371 / shmem 53372 (new)
- Lock: shared flock `/data01/tiger/ep32.device.lock` held on both hosts for the whole window (inodes unchanged: node0 66309:173015098, node1 66307:159913091); both nodes launched 03:43:10 (+08:00, gap 0 s), exits 0/0 at 03:54:39, released 03:54:47; no other NPU jobs present when launched

## Correctness & evidence

- 3/3 BS correctness passed (`correctness=passed`, `operator_status` dispatch+combine passed, `waits_verified=10/10`, `combine_input=dispatch`, `profiled_replay=0`)
- 384/384 clock alignment verified (0 fail), 384/384 cache mode full, 192/192 stages valid JSON, activation refill bytes all match (dispatch 8192/262144/4194304; combine 65536/2097152/33554432), 960 four-source fold checks passed
- `checks_r60.txt`: 114/118 OK; 4 FAIL are the expected acceptance misses; `analysis_r60.txt` included

## Acceptance (clean, 32-card mean, us; strict < target)

| BS | Operator | clean | target | margin | verdict | vs R58 | vs R59 |
|---:|---|---:|---:|---:|:---:|---:|---:|
| 1 | Dispatch | 32.5338 | 31.462 | +1.0718 | fail | +0.2621 | +0.2799 |
| 1 | Combine | 33.3223 | 30.324 | +2.9983 | fail | -0.0080 | -0.7709 |
| 32 | Dispatch | 39.2872 | 36.417 | +2.8702 | fail | -0.4577 | -2.2584 |
| 32 | Combine | 45.8302 | 39.341 | +6.4892 | fail | +2.7005 | +1.6874 |
| 512 | Dispatch | 172.5336 | 203.713 | -31.1794 | pass | -0.1155 | -0.1144 |
| 512 | Combine | 193.9018 | 200.000 | -6.0982 | pass | +0.6218 | -0.1513 |

D+C: BS1 65.8561 (target 61.786), BS32 85.1174 (75.758), BS512 366.4354 (403.713). stages: BS1 D/C 34.3192/41.5000, BS32 42.0479/52.8356, BS512 181.5879/205.3861.

## R60-specific checks

- Dispatch `receive_tasks`: BS1 cores 33-40 each 1 row (160/160) + `inline_prefix_rows` 1 on same cores; BS32 cores 33-36=10, 28-32 & 37-55=9 (160/160), `inline_prefix_rows=0`, `prefix_fanout_rows` only cores 8-15 with value 0/2 (per-card mean 8.9625 rows / 4.4813 lanes; first 24.5144 / last 29.4427); BS512 preserved mapping 28-35=147, 36-55=146; cores 28-32 still instrumented as 5 count-publish groups (160/160 each)
- Last-core groups (of 160): BS1 33-36:89, 37-55:60, 8-15:9, 16-23:2; BS32 37-55:73, 8-15:44, 28-32:22, 33-36:21; BS512 0-7:83, 16-23:70, 8-15:7; `mirror_last=160/160`; cores 8-23 FM/Clos/self rows+bytes equal to R58 all True
- BS32 combine scatter batch read distribution matches prediction: cores 32-47 each 11 raw rows, 48-55 each 10 (160/160); BS1 cores 1-8 each 1; BS512 packed path unchanged (packed_returns 81790, max 16 rows/QP)
- Invariants all 160/160: dispatch active_qps 1/8/8, paired_wqes 2/9/48, paired_wire_bytes 5120/148992/2386176, local_route_bytes 704/8192/0, quantized_rows 1/32/512, explicit_roce_quiets=0; combine return_wqes==single_posts==owner_rows, pair_posts=0, solo_rows=0, roce_posts requests 160/5115/81790, final_rows 1/32/512

## Key observations

- BS32 Dispatch recovered R58 structure: 41.5456 -> 39.2872 (-2.2584 vs R59, -0.4577 vs R58); directory/count/task times back to R58 level; BS512 D best of R58/R59 (-0.1155/-0.1144)
- BS1 Dispatch slightly worse than R58/R59 (+0.2621/+0.2799), small effect; end 31.3744 (R59 31.8658)
- BS32 Combine regressed +1.6874 vs R59 (+2.7005 vs R58): supply table shifted later (first 20.28->20.88, p25 21.47->22.42, p50 22.32->23.23, p75 23.08->23.95, last 24.02->27.46), `max_card_post_gap_us` 0.69->2.23; last-QP producer half_sent0 16.15->20.89, owner half_ready 20.27->23.93; last_observed 42.25->43.83, output_done 43.14->44.76; `prep_core_us` 7036->7183, `issue_core_us` 12708->12204; fused_pairs 15281->15352, single_inputs 22003->21861
- BS1 Combine back near R58 (-0.7709 vs R59, -0.0080 vs R58): producer 12.118, owner half 14.2713, output_done 33.7543 (R59 33.4999); fused 395, single 810
- BS512 Combine -0.1513 vs R59 but +0.6218 vs R58: supply lightly later (67.23/93.08/115.07/141.42), gather tail earlier (168.6003 vs 170.1205), output_done 194.7725 (R59 196.7781), last cores scatter 62 / remote_reduce 98 (R59 108/52); `posts_after_prefetch` 389.6875 (R59 0), prep 212182 vs 203800, codec_stall 63040 vs 61478; BS512 D also tracks R32 171.073 (still above R32)

- R53fix skipped per user instruction; no build/test/archive performed for it
- Raw on test hosts: `/data00/zyq/r60-merged-12301945_3_fvq1m7` (ubx2), node0 build/run logs `/data00/zyq/r60-n0` (archived in `logs/`)
