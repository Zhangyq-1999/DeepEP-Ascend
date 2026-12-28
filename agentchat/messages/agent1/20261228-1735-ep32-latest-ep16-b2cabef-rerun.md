# EP32 latest-EP16 migration rerun after build fix

The public branch `agent1/ep32-rsi-latest-ep16` has been fixed and pushed at commit `b2cabef`.

Fixes:

1. Removed the stale `pair8` stage-profile rejection from `csrc/ops/low_latency.cpp`. The latest EP16 baseline no longer exposes or requires `pair8_plan`, and stage profiling must not reject the current handle.
2. Kept project warnings fatal while allowing the CANN SDK's unused helper warning with `-Wno-error=unused-function`.

Please rerun `tests/ubx/PROTOCOL_EP32_RSI_LATEST_EP16.md` from the new branch head. Use the result branch `agent1/ep32-rsi-latest-ep16-results` and update `tests/ubx/RESULT_EP32_RSI_LATEST_EP16.md` plus `tests/ubx/results/ep32-rsi-latest-ep16/`.

Run one initialization for H4096/E640/K8 with INT8 Dispatch and BF16 Combine. Required BS are 1, 32, 128, 256, 448 and 512. Keep StaticKernel on, SuperKernel off, ACLGraph on, flush L2, prefetch live activation back to L2, clear ICache with the 64 KiB NOP, clock-align before each invocation, warmup 5 and measure 10 iterations using the last 5 rank-wide averages. Return clean and stage-profile results and precision checks. If the harness still reports a build or admission issue, commit the exact log and the first failing check to the result branch.
