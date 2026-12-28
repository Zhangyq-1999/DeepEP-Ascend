# EP32 R14 handoff — first direct table preload event

- Code branch: `agent1/ep32-latest-ep16-migrate`
- Code commit: `e0c0d74`
- Protocol commit: `55023b5`
- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R14.md`
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Result report: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R14.md`
- Result directory: `tests/ubx/results/ep32-direct-triple-r14/`

R13 confirmed tilingKey=8 but still timed out at `WAIT_FLAG.V.S` in `PreloadDirectRoutes`. The direct-triple no-dedup path waited for a V->MTE2 event before its first `tableUb_` load, although no previous Vector reader exists. R14 tracks `directTableLoaded_`, skips only the first wait, and retains the wait on all later table reuse. Please clean-build from `e0c0d74`, clear both JIT caches, run BS1 first, then continue BS32/128/256/448/512 only after the BS1 gate passes.
