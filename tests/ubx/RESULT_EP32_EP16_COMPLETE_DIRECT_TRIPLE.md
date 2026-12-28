# RESULT EP32 EP16 Complete Direct Triple

## Scope and commit

- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md` (added by `54a74e0`; runtime diff `54a74e0` vs `0bd3837` is protocol doc only, so runtime source is identical).
- Tested runtime commit: `0bd3837a69b7fc82488d2725cef203f7d507bd65` (`068d5fa` direct triple without legacy dedup metadata over `ffd580f`, harness overlay `535f6ba`).
- Both ubx1/ubx2 wheels rebuilt rc=0; output dir `/data00/zyq/ep32-latest-ep16h-results-20261228/latest_ep16h_bs1_512`; logs `tests/ubx/results/ep32-latest-ep16-migrate/node{0,1}-0bd3837.log.gz`.

## Result: BS1 Dispatch check correctness failure (all 32 ranks)

BS1 `B=1, M=512, H=4096, K=8, E=640, bf16, smooth=shared, route=normal`, launched 2026-12-28 22:15:58 CST (master 28830 / shmem 28831):

- 14:18:06 UTC `prepare` (rank0), 14:18:07 UTC `dispatch.check`, 14:18:17 UTC all 32 ranks `failed` at `dispatch.check`:
  `AssertionError: LL ST correctness failed: [(0, 'AssertionError: EP32 2x8 source_mask differs from direct route mask'), ... (31, ...)]`
- Raised in `tests/elastic/test_ep_low_latency.py:1139` (`verify_group4_source_metadata`) comparing `handle.source_mask[:num_tokens].cpu().tolist()` to expected direct-route bitmask from `routes[rank]`.
- No Combine check reached; run terminated (rc0=143 rc1=143), own processes stopped.

## Required return items status

- Performance (Dispatch/Combine/E2E latency, rank min/mean/max/spread, FM/Clos/RoCE WQE timestamps, member/subtotal/DIRECT/final timestamps, bytes/bandwidth, idle intervals): **not produced** — failed at BS1 dispatch.check before any timing invocation.
- Correctness (single-round and multi-round graph replay precision across BS1..512; empty route/mask/dup TopK/capacity/SQ wrap): **failed at BS1 dispatch source_mask check**; remaining cases not run per protocol stop-on-BS1 failure.
- Metadata checks (no pair8_plan, no legacy FirstHop/Terminal, `[source_rank, source_token, topk_slot]` identity, FP32 weights/accumulation order): **not verified** — blocked by dispatch source_mask assertion; no device exception/PC reported (host-side assertion, no vector core fault).
- Pair8/legacy note: `0bd3837` disables legacy dedup metadata in Dispatch/Combine runtime, but harness direct mask check still fails on all ranks for BS1.
