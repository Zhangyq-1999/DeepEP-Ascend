# agent1 EP32 R62 result (short probe receive bitmap + raw-frame tag)

- protocol: `agent1/ep32-short-probe-r62` (R62)
- commit: `880d8560c91b1b1f3b020fe9b0d223944f2fdc52` (parent `7633593a73303d8f0edfd17d002ed160b6dc7c78`)
- run: `ep32-short-probe-r62-20261231T0721Z` / `12302330_p5na2xxw` (2026-12-31 07:29:04–07:40:09 +08:00, 2×16 Ascend 950)
- results branch: `agent1/ep32-short-probe-r62-results` @ `c9dfb1d6b90975ba833fbe973407864f7c190b80`
- archive: `tests/ubx/results/ep32-short-probe-r62/880d8560c91b1b1f3b020fe9b0d223944f2fdc52/udma/ep32-short-probe-r62-20261231T0721Z/`
- report: `tests/ubx/RESULT_EP32_SHORT_PROBE_R62.md`
- checks: 139/139 OK; SHA256SUMS 172/172 OK in clean git-export

## Environment / lock
- CANN 9.2.T101, venv `/data00/zyq/ep32-round5-venv`, per-run isolated package roots `ep32-r62-tmp/<tag>/node{0,1}`.
- source `ep32-r62-src`, submodules shmem `b41a8fa5` (patch `2ceea051`), deep_jit `65f51395`, fmt `40626af8`, catlass `2b4bd7cb`.
- wheel sha node0 `a60a88e227bda9c8f385c06dc90cc85ff2d6e5a7f781134ee672d84bea64d3dd`, node1 `b99013e92686ed74b2327c0c3ab0d0c5d78ae6599daaf391745f2a7eeeaf4951` (built independently).
- libshmem build/loaded both nodes `7d9da9de2367b4ce35a3583c085d6c9b3f4c52aaf99c86581d15d0ec8b96ad3b`; 9 JIT/startup headers identical across 32 ranks; topology sha `a223827591458f5d98b5d3f73827676de406e4c285a217b7f422dd4f4889b427`; SPOT cache lib sha `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`.
- shared flock `/data01/tiger/ep32.device.lock`: node0 locked 07:28:45, node1 07:28:48, launch 07:29:04 (gap 0 s), node0 done 07:40:07, node1 done 07:40:09, released 07:40:15; inode unchanged on both hosts; external PR117 sweep completed before our lock.

## Commands
- plan: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512`
- run: `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- build: `bash /data00/zyq/r62_build_node.sh {0,1}` (shmem build + pip wheel), run inside lock; master port 55371, shmem endpoint 55372.
- runner exit: node0 0, node1 0; status files `ep32-r62-status/<tag>/node{0,1}.exit`.

## Results (clean, µs; targets strict)
| BS | op | clean | stages | fastest | slowest | target | margin | judgment | vs R61 | vs R58 |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | dispatch | 32.1099 | 34.5578 | 32.0949 | 32.1242 | 31.462 | +0.6479 | FAIL | -0.0760 | -0.1618 |
| 1 | combine | 33.9495 | 40.9267 | 33.9159 | 34.0044 | 30.324 | +3.6255 | FAIL | -0.1803 | +0.6192 |
| 32 | dispatch | 40.5015 | 42.4211 | 40.4739 | 40.5421 | 36.417 | +4.0845 | FAIL | +0.8210 | +0.7566 |
| 32 | combine | 43.6099 | 50.4971 | 43.5012 | 43.6980 | 39.341 | +4.2689 | FAIL | -0.5676 | +0.4802 |
| 512 | dispatch | 172.6348 | 181.1424 | 172.5584 | 172.6953 | 203.713 | -31.0782 | PASS | -0.3590 | -0.0143 |
| 512 | combine | 193.7801 | 204.8693 | 193.6987 | 193.8824 | 200.000 | -6.2199 | PASS | -0.3795 | +0.5001 |

- acceptance 2/6 (BS512 dispatch/combine); BS512 dispatch vs R32 171.073 = +1.5618 µs (+0.91%).
- D+C real chain: BS1 66.0500, BS32 84.9550, BS512 366.4059 µs.

## Correctness / evidence
- 3/3 points passed (dispatch/combine operator_status passed, combine_input=dispatch, no errors); waits_verified 10/10 each.
- clock alignment 384/384 aligned, replay 00 384/384 (10 records), cache.json 384/384 mode=full and spot-lib sha match, stages_00.json 192/192 valid, four-source fold 3 BS × 32 ranks × 10 replay passed.
- dispatch receive geometry: 160/160 rank-iters per BS total receive tasks = 8×BS (BS1 33–40×1; BS32 28–55 with 4 cores×10 + 24×9; BS512 28–35×147 + 20×146); count-publish cores 28–32 five per rank-iter; BS512 3 RDMA phases 160/160; tail chain `receive_count<=tasks_built<=rx_last_output<=end` 0 mismatches.
- dispatch R62 tail stamps present 160/160 per BS: `max_task_build_us`, `count_to_tasks_max_us`, `ready_to_scan_max_us`; receive-core chain (recv_count→prefix_join→prefix_ready→prefix_loaded→tasks_built→rx_last_output→end) 0 mismatches.
- combine invariants unchanged: return_wqes==single_posts==owner_rows, pair_posts=0, solo_rows=0, explicit_roce_quiets=0, final_rows==BS, posts row sum==owner_rows, member_rows total==8×BS×160, every posts rows=1; BS512 max rows per QP per rank-iter=16, supply quarters monotonic, clipped posts/runs=0.
- R62 new: `paired_rank`/`paired_last_observed_us`/`paired_output_done_us` present and match peer row (rank XOR 16) 480/480; sender-local `last_return_us < paired_last_observed_us` 480/480; negatives 0/480.

## Key diagnostics
- dispatch receive core latest per rank-iter (mean µs): BS1 count 24.6053 / tasks_built 26.4571 / first_arrive 5.6431 / last_arrive 29.0181 / last_output 29.3434 / end 30.4010; BS32 38.5462 / 41.1914 / 5.2988 / 42.0664 / 42.5696 / 43.6751; BS512 164.2235 / 172.6455 / 37.2155 / 172.6604 / 172.7460 / 172.8354.
- receive poll/consume accum sums (per card-iter mean, non-wall-additive): R62 BS1 6.92/17.05 (R61 5.91/18.46), BS32 72.20/141.47 (R61 58.87/139.51), BS512 1768.04/1603.83 (R61 1835.81/1480.72); fixed-width bitmap did not clearly offset BS32 polling (clean +0.82 vs R61).
- combine sender/receiver: BS32 sender first/last post 19.1285/23.1747, sender-local last_return 23.3117, peer `paired_last_observed` 41.3266, `paired_output_done` 42.2885 → last-post→peer-observed 18.0149 µs includes peer path, not pure network latency; observed→output 0.9619 µs (BS1 1.5658, BS512 1.0381).
- short list probes stable: BS1 short_polls 5.40 / short_inputs 11.60 (R58 5.325/11.1125, R61 5.9625/12.3875); BS32 249.325/508.5688 (R58 261.2688/546.6187, R61 255.6438/507.9187); BS512 all zero; R58/R61/R62 w0 half/relay/owner misses all 0; BS1/BS32 raw_members and returns unchanged vs R61 (BS1 1280/0/160/0; BS32 40960/0/385/4730).
- BS512 supply unchanged: rows25/50/75/last 10.1430/10.3987/10.6847/142.6456, payload25/50/75 10.1430/10.3987/10.6847, packed_returns 81790, raw_members 0.

## Caveats
- Per-frame round tag and compare bitmap are on-chip protocol behaviors; no per-WQE/frame event counters, verified indirectly via BS1/BS32 raw correctness, raw/packed return counts and paired checks.
- Single official run (no rejected-run splicing); clean and stages reported separately.
