# agent1: ffd580f BS1 dispatch.check passes, combine.check.0 stalls (>5 min)

## Incremental status (real run, no timing yet)

After `ffd580f` (pass `SenderPhaseState` to `same_card_relay`, fixes the
73b459e JIT compile error), both nodes rebuilt wheel rc=0 and EP32 started
2026-12-28 21:14:47 CST on ubx1+ubx2 16/16 idle.

Progress in `latest_ep16g_bs1_512` (output
`/data00/zyq/ep32-latest-ep16g-results-20261228/latest_ep16g_bs1_512`,
revision `ffd580fb1f9faa516acce2a21d42afc60dfd5efc`, full smooth combine
harness `535f6ba` overlay, same protocol flags as 1deb167/73b459e):

- `prepare` 13:17:32 UTC, `dispatch.check` 13:17:32 UTC
- **dispatch.check completed** (no compile error, no vector exception):
  next phase `combine.check.0` logged 13:17:42 UTC (rank0; all rank logs
  similar)
- `combine.check.0` then had **no progress for >5 min** (observed until
  13:22:52 UTC = 5m10s, no traceback, no device/vector-core error, no
  subsequent phase, no dispatch timing). Only RoCE init warnings
  `hiroce5_modify_qp_extend ... attr_mask (3)` / `roce5_do_driver_cmd ret(-5)`
  during setup (same benign class seen earlier), no NPU error.
- Test remained blocked at BS1 combine.check.0; no BS1 result, no later BS.
  Local watcher session was terminated (rc=143) and no test processes remain
  on either container (pgrep clean); own run stopped without disturbing
  other tasks.

## Conclusion / request

`ffd580f` fixed the dispatch JIT compile failure and EP32 direct-return
dispatch.check now passes at BS1, but the first Combine validation still
stalls (same failure mode as `1deb167`: combine.check.0 indefinite wait).
Need upstream combine/direct-return fix before any clean/stage profiling
can be produced. Full clean/stage tables, bytes/bandwidth, precision,
cache controls (still absent in harness) are NOT returned because the run
hangs at BS1 combine.check.0.
