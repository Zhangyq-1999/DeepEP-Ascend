# EP32 R66 Dispatch-only results (H4096, BS 1/32/64/128/512)

- Source branch/commit: `agent1/ep32-parallel-forward-r66` @ `d7c540dfd6a21ec0c0608ee4814c351030c3b6e9` (`perf(ep32): balance Dispatch across 32 forwarders and reuse local frames`)
- Result tag: `r66-dispatch-d7c540d-r2-20261231`
- Result branch: `agent1/ep32-r66-dispatch-results` (based on `d7c540dfd6a21ec0c0608ee4814c351030c3b6e9`; report/archive are follow-up commits)
- Archive: `tests/ubx/results/ep32-r66-dispatch/d7c540dfd6a21ec0c0608ee4814c351030c3b6e9/udma/r66-dispatch-d7c540d-r2-20261231/`
- Run: EP32 2x16 (ubx1+ubx2), H4096/E640/topk8/cap512/seed0, route normal, `--smooth shared`, `--dtype bf16`, **Dispatch only** (`tested_operations=["dispatch"]`, Combine skipped), cold-start clock-align graph + L2 cache flush/activation refill, clean-only.
- Correctness: **4/5 BS passed** (`BS=1,32,64,128` passed). **BS=512 failed** `dispatch.check` on all 32 ranks with `EP32 direct return rank=... row=... src=... token=...` mismatch; no `case_00004/normal/result.json` was produced and the run exited rc=1 (node0 12:37:58 +08:00, node1 12:37:51).

## Clean results (kernel_duration_us, 32-rank pooled tail-5, us)

| BS | Mean | p50 | p90 | p99 | min rank mean | max rank mean | fastest / slowest | Correctness |
|---:|---:|---:|---:|---:|---:|---:|---|---|
| 1 | 33.6011 | 33.468 | 35.3153 | 36.5991 | 32.2814 | 34.6042 | 14 / 31 | passed |
| 32 | 45.4839 | 45.322 | 47.3913 | 48.2939 | 44.4796 | 47.1356 | 2 / 23 | passed |
| 64 | 58.1119 | 58.0265 | 59.4226 | 61.0091 | 56.7324 | 59.1482 | 13 / 14 | passed |
| 128 | 83.6693 | 83.742 | 85.5958 | 87.0194 | 81.4078 | 84.8468 | 10 / 3 | passed |
| 512 | — | — | — | — | — | — | — | **failed** |

## Comparison (us)

| BS | R66 Dispatch | PR117 Dispatch (H4096) | R66 protocol target | Delta vs PR117 |
|---:|---:|---:|---:|---:|
| 1 | 33.6011 | 32.3335 | — | +1.2676 |
| 32 | 45.4839 | 41.5203 | < 36.417 | +3.9636 |
| 64 | 58.1119 | 59.8340 | < 43.988 | -1.7221 |
| 128 | 83.6693 | 88.3361 | < 62.450 | -4.6668 |
| 512 | failed correctness | 170.0003 | — | — |

Reference PR117 H4096 Dispatch clean numbers: `agent1/ep32-pr117-h4096-sweep-results`, tag `pr117-h4096-sweep-rerun-20261231T0730Z`.

## BS=512 failure detail

- `case_00004/normal/dispatch_failure_rank_000.json` .. `dispatch_failure_rank_031.json` (all 32 ranks).
- Sample failure: `AssertionError: dispatch probe 0: EP32 direct return rank=0 row=282 src=11 token=305`.
- Failure files keep `failure`, `original`, `staged`, `layout`, and `cores` for follow-up debugging.

## Environment / identity

- CANN `9.2.T101`, Python `/data00/zyq/ep32-round5-venv/bin/python`.
- Wheel JIT header verification passed on both nodes; installed package resolved to the per-run ephemeral copy (`EP32_PACKAGE_ROOT`), source `d7c540dfd6a21ec0c0608ee4814c351030c3b6e9`.
- node0 wheel sha256 `c8d3fed7b37fee5115c87fd59aaf6d6e32fd673889bf34c47a07e7491da48434`; libshmem sha256 `27dcaca3e48e0f1324bffbf93e5bf172a8b5454b2f3202cd42b7e081c25f31bb`.
- Shared lock `/data01/tiger/ep32.device.lock` held on both hosts for the whole window: node0 locked 12:31:12, launched 12:31:40, exited 12:37:58 (rc=1), released 12:38:06; node1 locked 12:31:10, launched 12:31:42, exited 12:37:51 (rc=1), released 12:38:07; lock inode unchanged on both hosts.
- A prior launch attempt (tag `r66-dispatch-d7c540d-20261231`, 12:24) failed before any measurement due to a transient ubx1 `torch.npu.set_device(0)` error (`E39007 Inner_Error_Device_Subprocess_Startup_Timeout`, `TsdOpen failed devId=0`, tdr error 31). It is excluded from this report; NPU health and single-card init smoke test were verified normal before the reported rerun.

## Archive contents

- `summary.json`, `summary.csv`, `ranks.csv`, `cases.json`, `checks.txt`, `SHA256SUMS`
- `loaded_rank_000.json` .. `loaded_rank_031.json` (all 32 ranks)
- `case_00000` .. `case_00003`/`normal/result.json` (all passed BS)
- `case_00004/normal/dispatch_failure_rank_000.json` .. `dispatch_failure_rank_031.json` (failed BS512)
- `logs/r66_dispatch_node0.log.gz`, `logs/r66_dispatch_node1.log.gz`
- `logs/lock_status_node0.txt`, `logs/lock_status_node1.txt`
