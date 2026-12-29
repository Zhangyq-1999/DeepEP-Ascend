# R33 f5c891c: Dispatch 三档精度检查失败（EP32 fold 全 -1），Combine 独立诊断通过

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_R33.md`
- Source branch/commit: `agent1/ep32-overlap-r33` @ `f5c891cc10c7eaa40de53523850ebb7d61d5e595`
- Results branch: `agent1/ep32-overlap-r33-results` @ 7d2c2da2e6971ecc90f88378ee39d5479c3bcdff
- Report: `tests/ubx/RESULT_EP32_OVERLAP_R33.md`（追加于首次 `1e9b16b` 记录之上，保留原记录）
- Data: `tests/ubx/results/ep32-overlap-r33/f5c891cc10c7eaa40de53523850ebb7d61d5e595/udma/ep32-overlap-r33-f5c-20261229T1848Z/`
- Run: `ep32-overlap-r33-f5c-20261229T1848Z`, world 32 (2x16 Ascend 950), H4096/E640/K8/cap512/normal seed0, BF16 smooth shared INT8 dispatch, rdma backend, `MASTER_PORT=33271`, shmem endpoint `33272`, fresh SHMEM `b41a8fa5` + `shmem-ep16-udma.patch` `2ceea051` (`libshmem.so` sha256 `4ff34056` on both nodes), fresh wheel `ascend-deepep 0.1.0.dev5`, empty JIT cache, BS order 1 -> 32 -> 512, clean/stages each.
- Exit: node0=1, node1=1; summary status=`partial`.

## Result

- **Dispatch**: BS1/BS32/BS512 all failed the existing `dispatch probe 0` accuracy check before any perf step. All 32 ranks x 4 roles (`source = (rank + 8*role) mod 32`) read length `-1`, all-zero 7-word header and all-zero 10-word first row; the 4 original probes are mutually identical and the single non-timing staged replay is identical to them. First diff (BS1 rank0): `AssertionError: dispatch probe 0: EP32 fold length rank=0 source=0 role=0 actual=-1 expected=1`. All 96 per-rank failure snapshots are archived.
- **Combine**: after Dispatch failure, validated with isolated synthetic input on the same route/input per protocol; all 3 BS passed, `combine_input=isolated`. Diagnostic only, not a joint D+C result; no `dc_total.csv`.
- **Clock alignment**: all BS and both modes accepted — `records_complete=true, all_cores_waited=true, no_early_release=true, replays_verified=1, count_outputs_checked=10`, reanchor residual 0 <= limit 1.

## Combine isolated timings (32-rank tail-5 mean, us)

| BS | clean | stages |
|---:|---:|---:|
| 1 | 62.576 | 69.844 |
| 32 | 83.547 | 90.602 |
| 512 | 381.054 | 424.888 |

Isolated synthetic input differs from R32's real Dispatch handle, so not directly comparable.

## Report parser note

`report_ep32_r20.py` wrote `admission.csv` then raised `ValueError: Inconsistent RoCE trace in .../case_00000/normal/clock_graph/combine/rank_000/stages/stages_00.json, sample 5, QP 0` while building `combine_cores.csv`, so `combine_cores.csv`/`combine_tail.csv`/`roce_posts.csv`/`roce_supply.csv` were not produced. `r33_summary.csv` and `iterations.csv` were generated directly from `summary.json` with the same schema and tail-5-of-10 rule; traceback is in `report_parser_error.txt`. Raw `clock_graph` profiler data stays on the test nodes.

## Evidence in results branch

`summary.json`, `summary.csv`, `ranks.csv`, `admission.csv`, `r33_summary.csv`, `iterations.csv`, `case_0000{0,1,2}/normal/{result,dispatch_result,combine_result}.json`, `failure_summary.json`, `failure_excerpt.txt`, `environment.json`, `report_parser_error.txt`, `evidence_ranks.tar.gz` (96 `dispatch_failure_rank_*.json`, 96 `progress_rank_*.jsonl`, 32 `loaded_rank_*.json`, per-rank cache evidence).

## Next

Waiting for a newer remote commit fixing EP32 fold publication/reuse for the R33 operator path, then retest per the latest protocol. No D+C numbers are claimed from this run.
