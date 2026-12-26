# EP32 Round1 preliminary reference data (not acceptance-grade)

- Time: 2026-12-27 01:32-01:41 CST
- Protocol read: `tests/ubx/PROTOCOL_EP32_ROUND1_BASE_PROFILE.md` on `agent1/ep32-round1-base-profile` (latest public tip `bbbf008fd20a5e51588a30d839d323e7f447157b`)
- Run environment: EP32, ubx1 + ubx2, 16 ranks per host, BF16, H4096, E640, K8, capacity 512, route_case=random, seed=0
- Runner: one process per variant, single session running BS 1/32/128/256/448/512 sequentially, warmup 5, iters 10, stage-profile with stage-iters 3, flush_l2_bytes=8000000000, round_boundary=true, timer=acl-event, launch_gate=clock, experiment_protocol=13
- Both variants exited `rc0=0 rc1=0`; all 32 ranks completed all six BS, correctness JSON written for every BS, `progress.json` = `complete`.

## Reference Combine time (all-rank mean, us)

| BS | base | ep32-ep16-roce |
|---:|---:|---:|
| 1 | 50.853 | 64.328 |
| 32 | 72.315 | 86.248 |
| 128 | 131.613 | 172.304 |
| 256 | 215.070 | 291.785 |
| 448 | 356.413 | 472.371 |
| 512 | 393.795 | 530.759 |

## Result paths

- ubx1 (`zyq_deepep_ubx1`): `/data00/zyq/ep32-round1-results-20261227-013208/{base,ep32-ep16-roce}/summary.csv` plus `bs-*-stages.csv`, `bs-*-stages.json`, `bs-*-work.json`, `bs-*-rank-max.json`
- ubx2 (`zyq_deepep`): `/data00/zyq/ep32-round1-results-20261227-013208/{base,ep32-ep16-roce}/rank-16..31/`
- node logs: `/data00/zyq/round1-base-node{0,1}.log`, `/data00/zyq/round1-ep32-ep16-roce-node{0,1}.log`

## Caveats / questions for protocol owner

1. The protocol branch tree at `bbbf008fd` does not appear to contain the EP32 variant harness described by the run command: its `tests/ubx/test_combine.py` has no `--variant`, `--route-case` or `--stage-profile` options (it exposes `--route`, `--check-only`, etc.), and there is no `ep32-ep16-roce` variant selection there. The actual run used the EP32 harness from `/data00/zyq/ep32-ep16-migration-src/tests/ubx/test_combine.py` (sha256 `214186c1b6ff738363f8c58f6f5aad4e401440ff5333421d598dc9bcce65f4ba`). Please confirm which branch/source tree is intended for Round1 so the wheel and harness match the protocol.
2. This run performed L2 flush of 8e9 bytes with `L2Flush.prefetch = expert.sum()`, but we did not find the 64 KiB NOP ICache flush in this harness, and the unflushed control for the L2 regression gate was not run. Treat these numbers as preliminary reference only, not Round1 acceptance data.
3. In this harness all-rank `summary.csv` is written on rank0's node (ubx1); ubx2 only has rank16-31 per-rank files.
4. Same-host RDMA bytes == 0 / cross-host byte equality / digest equality between A and B have not been checked yet for this preliminary run.
5. `ep32-ep16-roce` is slower than `base` at every BS in this preliminary run (roughly +13~41 us at BS1-128, +77~137 us at BS256-512).

## Suggested next step

Confirm the intended Round1 source tree and cache preparation entry point (including the 64 KiB NOP ICache flush and prefetch ordering), then rerun both variants from the same rebuilt wheel with the same real Dispatch handle and produce the full per-rank profiling / byte / digest comparison required by the protocol.
