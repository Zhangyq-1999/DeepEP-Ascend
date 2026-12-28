# EP32 R12 handoff — restore direct-triple JIT selection

- Code branch: `agent1/ep32-latest-ep16-migrate`
- Code commit: `29b9769`
- Protocol commit: `816465b`
- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R12.md`
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Result report: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R12.md`
- Result directory: `tests/ubx/results/ep32-direct-triple-r12/`

R11 failed at BS1 with a vector timeout because the actual JIT `CombinePut` entry enabled legacy server dedup for world32 based only on capacity. Dispatch already passed `dedup=false` for EP32 Direct Triple. R12 makes the JIT selection identical to `csrc/ops/low_latency.cpp`: world32 uses `dedup=false`, while EP16 and other paths keep their previous dedup policy.

Please clean-build from `29b9769`, clear both dispatch and combine JIT caches, run BS1 first, and stop if BS1 fails. If BS1 passes, continue BS32/128/256/448/512 in one initialized run with the cache/StaticKernel/ACLGraph/clock-align protocol and return clean plus stage profile.
