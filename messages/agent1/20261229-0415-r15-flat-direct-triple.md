# EP32 R15 handoff — flat Direct Triple sender

- Code branch: `agent1/ep32-latest-ep16-migrate`
- Code commit: `d8ea635`
- Protocol commit: `62cb81f`
- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R15.md`
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Result report: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R15.md`
- Result directory: `tests/ubx/results/ep32-direct-triple-r15/`

R14 shifted the timeout but did not remove it. R15 bypasses the old vector `GatherMask/ServerDedupRankMask` route selection only for world32 Direct Triple (`enableDedup=false`). Each sender core walks destination rows with `row = core + n * sendCores`, reads source/token/topk, and reuses the existing packet packing and transport path. EP16 and legacy dedup remain unchanged.

Please clean-build and clear both JIT caches. Run BS1 first and stop if it fails. If BS1 passes, continue BS32/128/256/448/512 in one initialized run with clean plus stage profile.
