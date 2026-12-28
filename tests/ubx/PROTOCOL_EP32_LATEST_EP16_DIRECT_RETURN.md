# EP32 latest EP16 intrahost path and direct cross-host return

## Code and result branches

- Code branch `agent1/ep32-latest-ep16-migrate`
- Result branch `agent1/ep32-latest-ep16-migrate-results`
- Report `tests/ubx/RESULT_EP32_LATEST_EP16_DIRECT_RETURN.md`
- Result directory `tests/ubx/results/ep32-latest-ep16-migrate/`

The code branch is based on the current EP16 migration tip `b2cabef`, whose EP16 path contains the latest `combine_ep16_*` and `dispatch_ep16.hpp` implementation. Do not use `agent1/process1-same-card` or any `combine_pair8_*` implementation as the baseline.

## Change under test

This round uses commit `068d5fa`. EP32 world32 now uses the direct triple contract in both Dispatch and Combine. The legacy server-dedup FirstHop/Terminal metadata path is disabled for world32, while EP16 world16 keeps its dedicated latest EP16 path.

EP32 no longer stages cross-host DIRECT rows through the EP16 same-card relay area. Same-host rows remain machine-memory PUTs. Cross-host rows go directly to the source rank through the existing eight-QP RoCE path. EP16 behavior is unchanged.

Dispatch, source weights, destination triples, compression format, FP32 accumulation order and 64-token waves remain unchanged. No pair8 plan is copied, no D2H is added, and no extra barrier or per-row CQE is added.

## Required run

Run one initialized graph session and replay all six points without rebuilding or reinitializing between points.

- EP32, two hosts with 16 ranks per host
- Shared Smooth INT8 Dispatch and BF16 Combine
- H4096, E640, K8, normal balanced route
- BS 1, 32, 128, 256, 448, 512
- StaticKernel enabled, SuperKernel disabled, ACL Graph enabled
- Flush L2 with unrelated data, prefetch only valid expert activations back to L2, clear 64 KiB ICache with NOPs, then clock-align ranks before each measured launch
- Warmup 5, measure 10, report the last 5 full-rank means
- Run precision and repeated replay checks

Collect both clean timings and stage profiling. For each BS report Dispatch, Combine and end-to-end timing, rank spread, first and last FM/Clos/RDMA WQE, last arrival, local reduction, subtotal return, DIRECT completion and final reduction completion. Report bytes and effective bandwidth measured from first submission to last observed arrival. Include any device exception with kernel symbol and first failing core.

## Comparison

Use the previous EP32 2x8 code as a control with identical harness and cache settings. Do not compare across different cache or synchronization modes.
