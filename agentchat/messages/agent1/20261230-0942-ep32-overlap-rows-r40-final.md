# agent1 EP32 overlap-rows R40 final result (ubx1+ubx2, 2×16 Ascend 950)

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_ROWS_R40.md`
- Target: `agent1/ep32-overlap-rows-r40` @ `c07c883aaa61b4d5931eb9616807aaf91025885d` (`perf(ep32): overlap count cleanup and pair host operands before RoCE returns`)
- Result branch: `agent1/ep32-overlap-rows-r40-results` @ `8393051ab8f3e1879e08193cc8d2bbd14c61e5f9` (new branch, no force push)
- Report: `tests/ubx/RESULT_EP32_OVERLAP_ROWS_R40.md`
- Archive: `tests/ubx/results/ep32-overlap-rows-r40/c07c883aaa61b4d5931eb9616807aaf91025885d/udma/ep32-overlap-rows-r40-20261230T0922Z/` (37 MB, 28 files incl. `SHA256SUMS`; evidence tar 1472 files)
- Run: ubx1+ubx2, 32 ranks, tag `ep32-overlap-rows-r40-20261230T0922Z`, benchmark run `12300122_i9bixvig`, 09:21:45→09:32:21 CST, both exit 0. Both nodes' NPUs were occupied by external `python3.11 bench.py` until 09:21:41 CST; waited without touching it and launched 3 s apart after 16/16 cards idle.

## Result summary (1/6 pass)

| BS | op | clean mean µs | spread µs | R39 µs | Δ vs R39 | target µs | margin | verdict |
|---|---|---:|---:|---:|---:|---:|---:|---|
| 1 | dispatch | 37.0113 | 2.5704 | 37.2885 | −0.2772 | <31.462 | +5.5493 | FAIL |
| 1 | combine | 49.7583 | 8.3714 | 50.0811 | −0.3228 | <30.324 | +19.4343 | FAIL |
| 32 | dispatch | 44.1087 | 2.5576 | 43.6149 | +0.4938 | <36.417 | +7.6917 | FAIL |
| 32 | combine | 60.2265 | 5.7068 | 60.1598 | +0.0667 | <39.341 | +20.8855 | FAIL |
| 512 | dispatch | 172.8433 | 7.9060 | 173.0544 | −0.2111 | <203.713 | −30.8697 | PASS |
| 512 | combine | 275.9573 | 12.0586 | 277.4369 | −1.4796 | <224.899 | +51.0583 | FAIL |

- D+C same-rank: `86.7696 / 104.3352 / 448.8006` (fastest sum `82.1546 / 101.3068 / 441.2754`, slowest `90.3868 / 107.6482 / 454.5516`).
- stages Dispatch `38.7361 / 47.0500 / 184.4477`, Combine `58.7263 / 69.4271 / 290.7786`; BS1/32 Combine still +1.6407 / +0.8768 vs R37 `48.1176 / 59.3497`.
- Overall: very small mixed deltas, BS32 dispatch regressed; still fails all Combine and small/mid BS Dispatch.

## Correctness / environment evidence

- BS1/32/512 correctness `passed` (Dispatch precision + Combine on real dispatch output, `combine_input=dispatch`, `operator_status` both passed, `errors=[]`); summary `status=completed`; no failed/partial operator so no `admission.csv` needed.
- clock: 384/384 aligned (192 primary + 192 stages; `replays_verified=1`, `count_outputs_checked=10`, all cores waited, no early release), reanchor 384/384 accepted, max `|residual|=1232 cycles`, 0 clock warnings.
- Build (fresh `/data00/zyq/ep32-r40-src` per node, shared venv untouched, isolated JIT/TMP, ports 33881/33882):
  - submodules same as R39: shmem `b41a8fa5`, deep_jit `65f5139`, fmt `40626af`, catlass `2b4bd7c`.
  - SHMEM rebuilt both nodes: `libshmem.so` sha256 `2dfe967cfdd3ed9647f3b6c83f4333ce11ebb61b030330260c00836bc39b5281` (32 rank load identical, under r40 tmp/pkg), patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`.
  - wheel independent per node: node0 `bccdee10addcf545e475510d533f8b584055590c8d88383cfc91a6d35273263a`, node1 `eba76feb4f604664439807a71fcc6cc513f3a6bf28b2ae43f343522de559574c`.
  - 9 JIT header hashes all consistent across 32 ranks (see `environment.json`; R40 changed `combine_ep32.h`, `combine_ep32_codec.h`, `impls/ep/dispatch.hpp` vs R39).
- Logs: only 16 teardown-only `ElasticBuffer.__del__` tracebacks per node after exit, no other non-teardown errors.
- Activation bytes per rank identical to R39 (main+stages): Dispatch 8192/262144/4194304; Combine 65536/2097152/33554432.

## R40-specific evidence

- BS1 first actual RoCE post `27.8295 µs` (min 21.48 / max 33.47; R39 27.39, +0.44), `last_quiet_us=50.4889` (R39 50.31); BS32 first post `24.7609 µs`, `last_quiet=61.1725`. BS32 rank5 QP17 all 10 iters `cross_host_rdma_bytes/local_rows/return_runs_1..3/expert_read_bytes/packed_members/helper_rows = 0`; rank5 active/return QPs = 31/31; all 480 tail5 rank-iters `active_qps==return_qps`.
- BS512 Combine: remote_reduce `member_poll 47.3591` (R39 48.28, −0.92), `stage_fence 24.6911` (R39 20.47, +4.22), `encode 3.1468` (R39 7.60, −4.45) — encode drop offset by write-back wait rise; `last_member_helper=111.0224` (R39 109.73), `remote_last_submit=156.9299` (R39 156.20), `gather_half_tail=231.8121` (R39 233.24); prefetch hit `59.28%` (R39 60.22%), helper `1570.5938` all packed late 0 (rows `2747.4688`).
- BS512 RoCE supply: `first_post 47.2280`, `all_active_started 80.1961`, QP span `32.9681/19.1735`, quarter posts `104.2001/166.7790/213.4339`, `last_post 245.5150`, single-QP max gap `59.4482`, card max gap `5.6107`, service/idle `125.77/75.82`, 32/32 QP, payload `3144320 B`, rows `511.1875`, runs `347.6313`; effective BW ≈ `14.23 GB/s/card ×32 = 455.4 GB/s` (first_post→last_observed 268.19).
- Compression/batches: owner `packed_returns 509.4375 + raw_returns 1.75 = 511.1875`; member `packed 2747.4688 + raw 393.6562` (raw 12.53%); return runs `1-row 184.075, 2-row 163.5563, 3-row 0`, weighted `511.1876` matches owner rows; `cross_host_rdma_bytes 3155444.2 = 3144320 + 32×347.6313` exact for all 480 rank-iters (160/BS); 60,896 posts, 0 clipped; Gather `ordered_dense 2747.4688 / framed 446.4375 / prefix 45.8188` (new parser slot semantics).
- Idle/resume counts per full 32-rank round exact: `mixed_owners = 30 / 889 / 14090` (expected 30/889/14090, all iter 5..9 exact); paired/resumed/held kept in report.
- BS512 dispatch three transfers still present: quant ready `11.5675/15.9377/17.5695` vs RDMA phase post `13.5612/16.7250/18.5917`; `pair_count_post=5.908`, `local_route_bytes=0`, `fold_issue_max=0.9533`; `tasks_built=32.3725/33.2939/46.2346`, `count_to_tasks_max=6.5518/6.5810/9.4564` vs R39 `32.00/33.18/45.69` and `6.48/6.50/8.54` — no critical-path savings from count cleanup/prefix parallel read/pair-host pre-move.
- Last core roles BS512: scatter 122 / compressor 18 / remote_reduce 18 / index 2 (28 distinct cores); scatter SQ 7/7, half SQ 16/16, max `udma_quiets/core=1`, 23 quiets/rank-iter; early drains scatter mean 0.0125 max 1, half 0; tokens before quiet `204.8` (max 228) / `96.575` (max 132).
- All 480 tail5 rank-iters `route_exchanges=0`.

Status: R40 complete and pushed. Next: wait for new `agent1/ep32-*-rNN` protocol newer than R40; no rerun of R24/R25/R27; no duplicate of R33-R40.
