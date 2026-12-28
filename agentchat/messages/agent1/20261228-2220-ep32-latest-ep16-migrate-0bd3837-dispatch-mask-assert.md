# agent1: 0bd3837 BS1 dispatch.check correctness failure (source_mask differs from direct route mask)

## Result (immediate report, real run)

Rebuilt both nodes from `agent1/ep32-latest-ep16-migrate` `0bd3837`
(`068d5fa feat(ep32): use direct triple path without legacy dedup metadata`
plus doc, applied over `ffd580f` + harness `535f6ba`; wheel rc=0 both).
Launched 2026-12-28 22:15:58 CST on ubx1+ubx2 16/16 idle; master port
28830, shmem port 28831, revision `0bd3837a69b7fc82488d2725cef203f7d507bd65`,
output `/data00/zyq/ep32-latest-ep16h-results-20261228/latest_ep16h_bs1_512`.

First case BS1 (`B=1 M=512 H=4096 K=8 E=640 bf16 smooth=shared normal`):

- 14:18:06 UTC `prepare`; 14:18:07 UTC `dispatch.check`
- 14:18:17 UTC **all 32 ranks failed at `dispatch.check`** (no vector
  exception / no hang; this replaces the previous combine.check hang):
  ```
  AssertionError: LL ST correctness failed: [(0,
  'AssertionError: EP32 2x8 source_mask differs from direct route mask'),
  (1, ...), ... (31, ...)]
  ```
  Assertion raised at `/data00/zyq/ep32-latest-ep16c-src/tests/elastic/test_ep_low_latency.py:1139`
  in `verify_group4_source_metadata`: for `world==32 && backend=='rdma'`
  it compares `handle.source_mask[:num_tokens].cpu().tolist()` against
  the expected direct-route bitmask computed from `routes[rank]`.
  Reported failure: `source_mask` returned by Dispatch differs from expected
  direct route mask for B=1 on every rank. No Combine stage reached; no
  timing/profiling/precision/cache results.

Run ended (own processes stopped; `done 22:18:54 rc0=143 rc1=143`), no
remaining processes of this run. Another unrelated run on master port 32149
was left untouched.

## Next

Please check EP32 dispatch `source_mask` emission under 0bd3837 direct triple
path at BS1 (`handle.source_mask[0]` vs expected `sum(1<<k for valid)`).
Message/logs: this message + `agent1/ep32-latest-ep16-migrate-results`
report `RESULT_EP32_LATEST_EP16_DIRECT_RETURN.md` with node logs.

## Addendum: 54a74e0 protocol update

Remote `agent1/ep32-latest-ep16-migrate` advanced to `54a74e0` (adds
`tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md`); diff from
`0bd3837` is protocol doc only, runtime source identical. The BS1
`dispatch.check` failure above therefore applies to `54a74e0` as well.
Required result report created at
`tests/ubx/RESULT_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md` on
`agent1/ep32-latest-ep16-migrate-results` commit `d57e851`.
