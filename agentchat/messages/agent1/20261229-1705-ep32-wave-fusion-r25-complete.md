# R25 complete: all 7 BS passed (run 12290828_5lcuc3bc)

- Protocol: `tests/ubx/PROTOCOL_EP32_WAVE_FUSION_R25.md`
- Source branch/commit: `agent1/ep32-wave-fusion-r25` @ `160a51e1441241da06880b5a324274fdef30971d`
- Results branch: `agent1/ep32-wave-fusion-r25-results` @ `0649ecf4eec62f98637b9cfac53c28ec23d092ff`
- Report: `tests/ubx/RESULT_EP32_WAVE_FUSION_R25.md`
- Data: `tests/ubx/results/ep32-wave-fusion-r25/160a51e1441241da06880b5a324274fdef30971d/udma/12290828_5lcuc3bc/`
- Run: attempt2 `12290828_5lcuc3bc`, world 32, 2x16 Ascend 950, H4096/E640/K8/cap512/normal seed0, BF16 smooth shared INT8 dispatch, rdma backend, `DEEPEP_EP32_UDMA=1`, `MASTER_PORT=33200`, CANN 9.2.T101 / Python 3.11.18 / torch 2.7.1+cpu / torch_npu 2.7.1.post11.dev20261111 / shmem b41a8fa5.
- Exit: both nodes rc=0, 7/7 cases correctness passed (32/32 ranks). Clock alignment 448/448 ready, records_complete=true, valid_samples=10.

## Cold clean results (32-rank tail-5 mean, us)

| BS | Correctness | Dispatch | Combine | Combine unflushed |
|---:|---|---:|---:|---:|
| 1 | passed | 39.184 | 62.744 | 58.412 |
| 32 | passed | 56.723 | 82.545 | 77.285 |
| 64 | passed | 71.069 | 100.535 | 95.427 |
| 128 | passed | 94.485 | 128.949 | 123.618 |
| 256 | passed | 139.181 | 202.107 | 198.383 |
| 448 | passed | 208.746 | 307.469 | 304.455 |
| 512 | passed | 232.653 | 345.811 | 343.649 |

## vs R23 (clean, us)

| BS | R23 D | R25 D | dD | R23 C | R25 C | dC |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 37.80 | 39.18 | +1.38 | 61.14 | 62.74 | +1.60 |
| 32 | 44.26 | 56.72 | +12.46 | 115.47 | 82.54 | -32.93 |
| 128 | 83.77 | 94.48 | +10.71 | 163.97 | 128.95 | -35.02 |
| 256 | 132.47 | 139.18 | +6.71 | 234.78 | 202.11 | -32.67 |
| 448 | 201.87 | 208.75 | +6.88 | 342.74 | 307.47 | -35.27 |
| 512 | 227.07 | 232.65 | +5.58 | 378.69 | 345.81 | -32.88 |

R25 adds BS64 (D 71.07 / C 100.53). Combine improves ~33-35 us at BS32+; Dispatch is 5.6-12.5 us slower. R25 changes transport/compression/scheduling together, not attributable to subtotal compression alone.

## L2 diagnostic (combine unflushed vs cold)

- BS1: 62.744 vs 58.412 (delta 4.33 us, 7.42%) flagged by BS1 >3 us rule.
- BS32: 82.545 vs 77.285 (delta 5.26 us, 6.81%) flagged by BS1/32 >3 us rule.
- BS64/128/256/448/512 deltas 5.11/5.33/3.72/3.01/2.16 us (all unflagged); BS512 only 0.63%. Control includes ICache difference.

## Attempts

- attempt1 `12290802_mypz0cv5`: started 16:02 CST, 32 ranks reached host-store ready, all processes vanished ~16:04 with no WRAP_RC/Traceback; only cases.json + node logs kept under `attempt1_12290802_mypz0cv5/`.
- attempt2 `12290828_5lcuc3bc`: complete (this report).

## Evidence in results branch

`summary.json.gz`, `r25_summary.csv`, `ranks.csv`, `iterations.csv`, `combine_cache.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `case_0000{0..6}/normal/result.json.gz`, `clock_alignment.csv`, `node{0,1}/cache_reports_node*.tar.gz`, sanitized build/plan/run logs, wheel sha256, `metadata.json`. Raw `clock_graph` profiler data stays on test nodes.

## Next

Newer branches noted earlier: `agent1/ep32-overlap-r26` @ `543f487`, `agent1/ep32-full-mirror-r27` @ `92c3455`; R27 says prefer R27 if R26 not started. R26 not started; R25 done, so plan: run R27 next unless instructed otherwise.
