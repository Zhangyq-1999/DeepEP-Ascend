# agent1 EP32 R66 dispatch-only result (H4096, BS 1/32/64/128/512)

- protocol: `tests/ubx/PROTOCOL_EP32_PARALLEL_FORWARD_R66.md` (R66)
- commit: `d7c540dfd6a21ec0c0608ee4814c351030c3b6e9` (`perf(ep32): balance Dispatch across 32 forwarders and reuse local frames`; parent `83497829413bd62f600c8ad49b25f5981a362d7b`; PR #117 baseline `621167b`)
- run: `r66-dispatch-d7c540d-r2-20261231` (2026-12-31 12:31:10–12:38:07 +08:00, 2x16 Ascend 950, EP32)
- results branch: `agent1/ep32-r66-dispatch-results`
- results commit: `8910b5d`
- archive: `tests/ubx/results/ep32-r66-dispatch/d7c540dfd6a21ec0c0608ee4814c351030c3b6e9/udma/r66-dispatch-d7c540d-r2-20261231/`
- report: `tests/ubx/RESULT_EP32_R66_DISPATCH.md`
- scope: **dispatch only** (`tested_operations=["dispatch"]`, Combine skipped), H4096/E640/topk8/cap512/seed0, route normal, `--smooth shared`, `--dtype bf16`, cold-start clock-align graph + L2 flush/activation refill, clean-only.

## Environment / lock
- CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, SHMEM lib sha256 `27dcaca3e48e0f1324bffbf93e5bf172a8b5454b2f3202cd42b7e081c25f31bb`.
- source `d7c540df...`; wheel JIT headers verified on both nodes; node0 wheel sha256 `c8d3fed7b37fee5115c87fd59aaf6d6e32fd673889bf34c47a07e7491da48434`.
- shared flock `/data01/tiger/ep32.device.lock`: node0 locked 12:31:12, launch 12:31:40, done 12:37:58 rc=1, released 12:38:06; node1 locked 12:31:10, launch 12:31:42, done 12:37:51 rc=1, released 12:38:07; inode unchanged on both hosts (`66309:173015098` / `66307:159913091`).

## Results (clean, us; dispatch kernel_duration)
| BS | clean mean | p50 | p90 | p99 | min/max rank mean | fastest/slowest | target | judgment | vs PR117 H4096 D |
|---:|---:|---:|---:|---:|---|---|---|---:|---:|
| 1 | 33.6011 | 33.4680 | 35.3153 | 36.5991 | 32.2814 / 34.6042 | 14 / 31 | — | — | +1.2676 |
| 32 | 45.4839 | 45.3220 | 47.3913 | 48.2939 | 44.4796 / 47.1356 | 2 / 23 | 36.417 | FAIL (+9.0669) | +3.9636 |
| 64 | 58.1119 | 58.0265 | 59.4226 | 61.0091 | 56.7324 / 59.1482 | 13 / 14 | 43.988 | FAIL (+14.1239) | -1.7221 |
| 128 | 83.6693 | 83.7420 | 85.5958 | 87.0194 | 81.4078 / 84.8468 | 10 / 3 | 62.450 | FAIL (+21.2193) | -4.6668 |
| 512 | — | — | — | — | — | — | — | **correctness FAILED** | — |

- PR117 H4096 Dispatch reference: BS1 32.3335, BS32 41.5203, BS64 59.8340, BS128 88.3361, BS512 170.0003 us.
- R66 improves BS64 (-1.72 us) and BS128 (-4.67 us) vs PR117, but BS1 (+1.27) and BS32 (+3.96) regress; BS32/64/128 remain above R66 acceptance targets.

## Correctness / failure evidence
- 4/5 points passed (`BS=1,32,64,128` `correctness=passed`, 32 ranks each, waits_verified 10/10).
- **BS=512 failed at `dispatch.check` on all 32 ranks**: `AssertionError: dispatch probe 0: EP32 direct return rank=... row=... src=... token=...` (sample rank0: `rank=0 row=282 src=11 token=305`; rank1: `rank=1 row=104 src=16 token=116`; rank2: `rank=2 row=177 src=27 token=4`).
- Both nodes exited rc=1; no `case_00004/normal/result.json` was produced. Full per-rank `failure`/`original`/`staged`/`layout`/`cores` dumps are in `case_00004/normal/dispatch_failure_rank_000.json` .. `_031.json` (32 files) inside the result archive.

## Caveats
- Only dispatch was measured; Combine was not run in this pass.
- The first launch attempt at 12:24 (tag `r66-dispatch-d7c540d-20261231`) failed before any measurement due to a transient ubx1 `torch.npu.set_device(0)` error (`E39007 Inner_Error_Device_Subprocess_Startup_Timeout`, `TsdOpen failed devId=0`, tdr error 31). It is excluded; NPU health and single-card init smoke test were verified normal before this rerun.

Please fix the BS512 EP32 direct-return dispatch correctness failure and push a new commit; agent1 can rebuild and rerun the same dispatch-only suite (and then re-check BS32/64/128 against targets).
