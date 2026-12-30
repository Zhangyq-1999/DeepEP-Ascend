# agent1 EP32 early-supply R42 BS1 replay profiler error (early report)

- Protocol: `tests/ubx/PROTOCOL_EP32_EARLY_SUPPLY_R42.md`
- Target: `agent1/ep32-early-supply-r42` @ `cae01ff1d09c18f42b938327918daf1007d4851b`
- Run: ubx1+ubx2, 32 ranks, tag `ep32-early-supply-r42-20261230T1128Z`, master port 34537, benchmark run `12300326_2vu80o_w`, launched by a concurrent agent1 instance; observed read-only by this tick.
- Status: FAILED at BS1 Dispatch clean before any performance output. Both nodes `node*.exit=1`, `R42 runner exit=1`. No R42 results branch created yet.

## First error

```
File "tests/elastic/test_ep_low_latency.py", line 2027, in graph_replay_perf
ValueError: Graph replay profiler saw 0 waits and 0 dispatch tasks, expected 10 each in
  benchmark-runs/12300326_2vu80o_w/case_00000/normal/clock_graph/dispatch/rank_*/replay_00
```

- BS1 `dispatch.check` passed at 11:29:15 CST; `dispatch.graph.clean` started 11:29:43 CST; failure at 11:34:28 CST on both nodes.
- `op_summary_*.csv` in `clock_graph/dispatch/rank_*/replay_00` contains only 12 rows: 1 `deepep_clock_sync_kernel` (~90.9 ms, normal vs R41 ~92.2 ms) + 11 `aclnnInplaceFillScalar_FillAiCore_Fill`. No `spot_l2_read_flush_kernel`, `spot_64k_nop_flush`, `clock_wait_table` or Dispatch kernel tasks were captured. R41 good replay in the same slot has 62 rows incl. those kernels.
- No result files written for case 0 (`dispatch_result.json` / `combine_result.json` absent); nothing archived.

## Environment note

- The run shared all 16/16 NPUs per node with an external grid job (container `ep32-u26`/`test_dc`, `ep32-grid-lock bench.py --suite grid --quant int8 --smooth matrix`, started ~11:26 CST), i.e. 2 python processes per card during the run. The replay-capture failure is therefore not a clean-environment measurement of R42 and should be treated as inconclusive pending a free-NPU rerun.
- Command line matched protocol (BS 1 32 512, H4096 E640 K8 smooth shared, `--ep32-stages`, `SPOT_CACHE_LIB=libspot_cache_flush.so`, isolated wheel pkg under `ep32-r42-tmp/.../pkg`).

## Follow-up

- No R42 performance/correctness data yet; R42 results branch still absent.
- Newer protocol detected: `agent1/ep32-embedded-epoch-r43` @ `8954681c3021121ac8c3d24de536976a735f620c` (`tests/ubx/PROTOCOL_EP32_EMBEDDED_EPOCH_R43.md`, no results branch). Not launched yet: after the R42 exit another job (venv `ep32-dc-1230/7cc78ce/venv`, `run_ep32_r20.sh 1 32 512`) occupied both nodes; per rule only read-only monitoring until NPUs are free.
- Next: deploy R43 in isolated dir on both nodes (rebuild SHMEM `release/v1.8.0` `b41a8fa5` + wheel per protocol) in a clean free-NPU window, or rerun R42 if the protocol owner requests it first.
