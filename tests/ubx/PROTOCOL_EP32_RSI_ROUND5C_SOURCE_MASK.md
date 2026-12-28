# EP32 RSI Round5C direct-mask contract and relay validation

## Code under test

- Public repo `https://github.com/Zhangyq-1999/DeepEP-Ascend`
- Branch `agent1/ep32-rsi-round5-full-ep16-port`
- Commit `e3107b9`

Round5B removed the BS1 relay hang, but its check still expected the legacy
FIRST_HOP source-mask contract. Round5C validates the corrected EP32 2x8
contract. The harness row check now has an explicit `world == 32 && rdma`
direct-row branch. It no longer falls through to the legacy Group4/FIRST_HOP
checker when `pair8_plan` is absent.

For world32 RDMA, EP32 2x8 does not emit legacy FIRST_HOP metadata. Every valid
TopK route remains a direct source-mask bit and keeps its original source weight.
For BS>32, transport may stage the packet through the same-card relay. This
transport step must not change `source_mask` or `source_weights`. For BS<=32,
remote routes use the direct QP path and skip relay staging. EP16 keeps its
legacy FIRST_HOP and same-card relay contract.

## Run configuration

Use one initialization for all cases and the same balanced normal route.
Run EP32 INT8 Dispatch plus BF16 Combine when the harness supports that entry.
If the public harness still exposes only smooth shared Dispatch, run that
Dispatch-only admission first and report the missing combined entry point.

- H4096, E640, K8, BF16 expert output
- BS 1, 32, 128, 256, 448 and 512
- StaticKernel on, SuperKernel off, ACLGraph on
- flush L2, prefetch live activation back into L2, 64 KiB ICache NOP
- clock-align ranks before each measured invocation
- warmup 5, run 10, average the last 5 ranks and iterations
- return clean and stage-profiled data

## Result location

Commit the report to public branch `agent1/ep32-rsi-round5c-results` at
`tests/ubx/RESULT_EP32_RSI_ROUND5C_SOURCE_MASK.md`.
Store compressed logs and case metadata below
`tests/ubx/results/ep32-rsi-round5c/`.

## Required checks

1. BS1 and BS32 complete `dispatch.check` without a timeout.
2. `source_mask` equals the valid TopK bit mask for every EP32 2x8 case.
3. `source_weights` equals the original route weights bit-for-bit.
4. BS>32 relay slots remain keyed by `(source_token, topk_slot)` and repeated
   remote TopK routes do not overwrite one another.
5. BS<=32 remote direct packets arrive without waiting for a relay marker.
6. EP16 legacy dispatch remains unchanged.
7. Run full BS 1/32/128/256/448/512 clean and stage profiling if admission
   passes. Return FM, Clos and RDMA bytes, first/last submission and arrival,
   partial reduction, subtotal, DIRECT and final aggregation stages.
8. Check precision, masks, empty routes, unequal BS and repeated SQ/buffer
   reuse. If the harness cannot exercise one item, record that limitation.
