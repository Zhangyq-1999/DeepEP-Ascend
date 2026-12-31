# agent1 EP32 R63 result (folded entry + dispatch flag scan shortening)

- protocol: `agent1/ep32-folded-entry-r63` (R63)
- commit: `ed65151aa2566ddb77bbc3de646fbbc0e9e37570` (parent R62 `880d8560c91b1b1f3b020fe9b0d223944f2fdc52`; PR #117 baseline `621167b`)
- run: `ep32-folded-entry-r63-20261231T0825Z` / `12310029_glt0wahv` (2026-12-31 08:27:47–08:39:05 +08:00, 2×16 Ascend 950, EP32)
- results branch: `agent1/ep32-folded-entry-r63-results` @ `744e4935fbacbb2cfe9363f153d1b17ae53baac2`
- archive: `tests/ubx/results/ep32-folded-entry-r63/ed65151aa2566ddb77bbc3de646fbbc0e9e37570/udma/ep32-folded-entry-r63-20261231T0825Z/`
- report: `tests/ubx/RESULT_EP32_FOLDED_ENTRY_R63.md`
- checks: 114/114 OK; `SHA256SUMS` 182/182 OK in clean `git archive` export; local `.gitattributes` = `* -text -eol`

## Environment / lock
- CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, isolated per-node install/JIT roots `ep32-r63-tmp/<tag>/node{0,1}`.
- source `ed65151aa...`, shmem submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`, EP16 patch sha `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`.
- wheel sha node0 `f2a3f41ec42618e97dbd5dc2634fc20783698ab81581815d50944fdbb72a9471`, node1 `79d4494811726741da3fc2d857bc277b52b6704b8fcaf528b4a7cb88205294ab` (independently built); rebuilt and actually loaded `libshmem.so` both nodes `eec5868f894f8ecf36a19688f564fe4506e16dbe1a3b8f140486a434126e6970`; 9 JIT/startup headers identical across 32 ranks; SPOT cache lib sha `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`.
- shared flock `/data01/tiger/ep32.device.lock` on both hosts: node0 start 08:23:22, node1 08:23:23, both locked 08:27:31, launch 08:27:47 (gap 0 s), node0 done 08:39:04 / node1 08:39:05, released 08:39:11; inode unchanged (node0 `66309:173015098`, node1 `66307:159913091`); external task held lock first, no interference/kill.

## Commands
- plan: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512`
- run: `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- build: `/data00/zyq/r63_build_node.sh {0,1}` (shmem rebuild + pip wheel), run inside lock; master port 56371, shmem endpoint 56372; runner exit node0 0 / node1 0.
- optional boundary scan: **not scanned** (no window allocated, `--boundary` not used, `dispatch_boundary.csv` not generated); no 128/129 boundary conclusion, further tuning not recommended from this run.

## Results (clean, µs; strict targets)
| BS | op | clean | stages | fastest | slowest | target | margin | judgment | vs R61 | vs R62 |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|---:|
| 1 | dispatch | 32.1835 | 34.6725 | 30.8844 | 33.3038 | 31.462 | +0.7215 | FAIL | -0.0024 | +0.0736 |
| 1 | combine | 34.1220 | 41.0668 | 31.7942 | 36.7520 | 30.324 | +3.7980 | FAIL | -0.0078 | +0.1725 |
| 32 | dispatch | 39.4626 | 42.6546 | 38.6638 | 40.7394 | 36.417 | +3.0456 | FAIL | -0.2179 | -1.0389 |
| 32 | combine | 43.4594 | 50.5428 | 42.8986 | 44.2202 | 39.341 | +4.1184 | FAIL | -0.7181 | -0.1505 |
| 512 | dispatch | 172.2052 | 182.8285 | 169.5018 | 175.7562 | 203.713 | -31.5078 | PASS | -0.7886 | -0.4296 |
| 512 | combine | 194.3892 | 205.1837 | 188.2250 | 200.5746 | 200.000 | -5.6108 | PASS | +0.2296 | +0.6091 |

- acceptance 2/6 (BS512 dispatch/combine); BS512 dispatch vs R32 171.073 = +1.1322 µs (+0.66%). D+C real chain: BS1 66.3054, BS32 82.9221, BS512 366.5944 µs (targets 61.786 / 75.758 / 403.713).
- PR #117 `621167b` reference (different env/build form, not attributable to one change): D/C BS1 32.3335/30.6775, BS32 41.5203/39.3598, BS512 170.0003/188.9611 µs.

## Folded entry check: MISS (not a dedicated folded-entry measurement)
- `csrc/runtime/jit.hpp` guard requires UB bytes == `262144U`; actual CombinePut template parameter / device UB bytes = **221184** (216 KiB), so `DEEPEP_EP32_FOLDED` was **not** inserted.
- both nodes, 2 `combine_put.*` variants each: `DEEPEP_EP32_FOLDED` occurrences 0/4; template `CombinePut<8, 4096, 8, 640, 221184, false, true, false/true>`.
- static sizes (identical both nodes): profile=false `kernel.o` 698024 B / `.text` 670064 B; profile=true `kernel.o` 803512 B / `.text` 775536 B.
- environment + JIT sources returned under archive `folded_jit/node{0,1}/` and `folded_check.txt`; per protocol no claim on folded-entry performance.

## Correctness / evidence
- 3/3 points passed (dispatch/combine `operator_status=passed`, `combine_input=dispatch`, no errors); waits_verified 10/10 each.
- clock/cache 384/384 (mode=full, spot cache sha matches), clock_alignment 384/384, replay_00 384/384 (10 records each), stages_00 192/192 (combine layout 128 fields, dispatch 640), four-source fold checks 960/960.
- dispatch invariants: receive geometry 160/160 per BS (BS1 cores 33–40×1; BS32 cores 28–55, 33–36×10 + 24×9; BS512 cores 28–55, 28–35×147 + 20×146); tail chain and receive-core chain 0 mismatch; `explicit_roce_quiets=0`; BS512 3 RDMA phases 160/160; raw/packed counts identical to R62 (BS1 1280/0/160/0; BS32 40960/0/385/4730; BS512 0/655360/0/81790), reuse_ticks_us all 0.
- dispatch tail roles (160 card-rounds): BS1 receive 159/expand 1 (R62 157/3); BS32 receive 115/expand 45 (R62 129/31); BS512 stripe 118/expand 42 (R62 107/53). BS32 receive poll/consume accum mean 59.065/141.552 µs (R62 72.199/141.468); kernel-time sums non-wall-clock. Worst card-round end: BS1 36.336 (r15,i5), BS32 42.875 (r25,i8), BS512 189.593 (r16,i7).
- combine pair checks: `paired_rank == rank XOR 16` and paired fields match 480/480; sender-local `last_return_us < paired_last_observed_us` 480/480. BS32 key triple: last_return **23.4723** (R62 23.3117 / protocol 23.312), paired_last_observed **41.3965** (R62 41.3266 / protocol 41.327), paired_output_done **42.3563** (R62 42.2885 / protocol 42.289) µs.
- combine short/wait probes: BS1 short_first_probe 5.9941 / half_ready 13.8839 / owner_ready 14.0145 (R62 5.9628 / 13.8361 / 13.9419); BS32 5.9517 / 15.3547 / 14.3114 (R62 6.0622 / 15.3334 / 14.2792); BS512 no short probes; short_polls BS1 5.3187, BS32 258.8875, BS512 0 (R62 5.4 / 249.325 / 0); w0 half/relay/owner misses all 0.
- combine invariants 480/480: `return_wqes == single_posts == owner_rows`, `pair_posts=0`, `solo_rows=0`, `explicit_roce_quiets=0`, `final_rows==BS`; posts row sum == owner_rows and every post rows=1; posts 160/5115/81790, payload 1,392,640/32,412,160/502,517,760 B; max rows per QP per rank-iter = 16 at BS512; member_rows 1280/40960/655360.
- BS512 supply: rows/payload 25/50/75_post = 67.2986/93.2903/115.8902 µs, last_post 142.6803, first_post 29.5781, prep_core 1340.5432, issue_core 576.3604, model_idle 13.0474, model_max_idle 3.4474, clipped_runs 0 (R62 67.4671/93.2872/115.7522/142.6456, prep 1339.095, issue 575.2869, model_idle 13.2749, max 3.2949).

## Caveats
- Folded specialized entry **not exercised**; R63 numbers are the general path. No boundary scan performed.
- Per-frame round tag/compare bitmap are on-chip behaviors with no per-WQE/frame event counters; verified indirectly via raw/packed correctness and combined counts. Single official run, no splicing; clean and stages reported separately (stages higher).
