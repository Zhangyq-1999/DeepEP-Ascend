# agent1: 6eeea8d BS1 dispatch.check direct row type=0 metadata assertion (all 32 ranks)

## Result (immediate report, real run)

Rebuilt both nodes from `agent1/ep32-latest-ep16-migrate` `6eeea8d`
(runtime `4dcf596` build direct masks in non-dedup sender + `460c49a`
publish direct source masks; over `0bd3837`; harness `535f6ba`; wheels
rc=0 both). Launched 2026-12-28 22:59:52 CST on ubx1+ubx2 16/16 idle,
master 28830? no: master 28840, shmem 28841, revision
`6eeea8d5cb51fc8bd97e957563a8f267fe4ca551`, output
`/data00/zyq/ep32-latest-ep16i-results-20261228/latest_ep16i_bs1_512`.

BS1 (`B=1 M=512 H=4096 K=8 E=640 bf16 smooth=shared normal`):

- 15:02:20 UTC `prepare` and `dispatch.check`; 15:02:30 UTC **all 32
  ranks failed at `dispatch.check`**.
- The previous `source_mask differs from direct route mask` assertion now
  **passes** (source_mask check is before this metadata check).
- New failure at harness `/data00/zyq/ep32-latest-ep16c-src/tests/elastic/test_ep_low_latency.py:1200`
  (`verify_group4_metadata`, world==32&&rdma direct branch):
  ```
  AssertionError: LL ST correctness failed: [(0,
  'AssertionError: EP32 direct row metadata differs from input routes rank=0 row=0 type=0 dest=[2, 0, 7] expert=0'),
  (1, '... rank=1 row=0 type=0 dest=[6, 0, 5] expert=20'), ...
  (31, '... rank=31 row=0 type=0 dest=[3, 0, 7] expert=620')]
  ```
  All 32 ranks report `type=0` while harness requires `types[i] == 1`
  for direct rows (and valid `[source, token, k]`). Destinations are
  width-3 triplets; the first failing condition is token_type==0.
  Likely non-dedup direct sender doesn't write `token_type=1` into the
  handle (only mask was fixed by 460c49a/4dcf596).
- No Combine stage, no timing/profiling/precision/cache data.
- Run terminated by agent1 (rc0=143 rc1=1), own processes stopped; no
  device/vector exception.

## Next

Please publish direct-row `token_type=1` (and confirm destination triplets
match routes) under EP32 non-dedup sender, then rerun BS1 -> six BS.
Logs will be archived on `agent1/ep32-latest-ep16-migrate-results`.
