# agent1 EP32 R64 short-launch result

- protocol: `agent1/ep32-short-launch-r64` (R64)
- commit: `1a6786b24ebc743db787f8119d449c363aaed0f5` (parent R63fix `8367fe6c06f743a849f600f852ef5256b98c3dca`; PR #117 baseline `621167b`)
- run: `ep32-short-launch-r64-20261231T0210Z` / `12310207_u5z3darc` (2026-12-31 10:06:23–10:16:20 +08:00, 2×16 Ascend 950, EP32)
- results branch: `agent1/ep32-short-launch-r64-results`
- results commit: `061b77fbadcd19891d049bd702650f67622dada5`
- archive: `tests/ubx/results/ep32-short-launch-r64/1a6786b24ebc743db787f8119d449c363aaed0f5/udma/12310207_u5z3darc/`
- report: `tests/ubx/RESULT_EP32_SHORT_LAUNCH_R64.md`
- checks: 133/133 OK, fails=0

## Environment / lock
- CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, isolated per-node install/JIT roots `ep32-r64-tmp/<tag>/node{0,1}`.
- source `1a6786b2...`, shmem submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`, EP16 UDMA patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`.
- wheel sha node0 `de0618e8a47446668dca26eee700e035335a5d72d5f37da965e5b7584785eed9`, node1 `05b4b1bb40548219127ed6d8d54cf4cd34ce3c42713d15a35ba942e775476b05`; rebuilt and actually loaded `libshmem.so` both nodes `0ed47844c823c60e3564c34cd8cd61c38cc484dd47fd848842835b2cb18cc090`; 9 JIT/startup headers identical across 32 ranks; SPOT cache lib sha `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`.
- shared flock `/data01/tiger/ep32.device.lock` on both hosts: node0 start 10:06:06, node1 10:06:07, both locked 10:06:10/11, launch 10:06:23 (simultaneous), node0 done 10:16:09 / node1 done 10:16:09, released 10:16:18 / 10:16:20; inode unchanged (node0 `66309:173015098`, node1 `66307:159913091`).
- preceding external PR117 H3840 sweep released the same lock at 10:01:44; preflight confirmed 16/16 NPU idle and no test processes on both nodes before GO.

## Commands
- plan: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512`
- run: `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- build: `/data00/zyq/r64_build_node.sh {0,1}` (shmem rebuild + pip wheel), run inside lock; master port 58371, shmem endpoint 58372; runner exit node0 0 / node1 0.

## Results (clean, µs; strict targets)
| BS | op | clean | stages | fastest | slowest | target | margin | judgment | vs R63fix |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|
| 1 | dispatch | 32.1133 | 33.9118 | 30.8236 | 33.3074 | 31.462 | +0.6513 | FAIL | +0.2077 (+0.65%) |
| 1 | combine | 31.1279 | 38.1309 | 29.1024 | 32.7664 | 30.324 | +0.8039 | FAIL | +0.3950 (+1.29%) |
| 32 | dispatch | 40.2264 | 42.1671 | 39.1440 | 40.9470 | 36.417 | +3.8094 | FAIL | +0.5291 (+1.33%) |
| 32 | combine | 39.8511 | 47.1488 | 38.8408 | 41.0486 | 39.341 | +0.5101 | FAIL | +0.1677 (+0.42%) |
| 512 | dispatch | 172.0692 | 181.6047 | 169.4024 | 176.6772 | 203.713 | -31.6438 | PASS | -0.5590 (-0.32%) |
| 512 | combine | 190.2666 | 199.9260 | 185.6698 | 195.1460 | 200.000 | -9.7334 | PASS | +0.4300 (+0.23%) |

- acceptance 2/6 (BS512 dispatch/combine); BS1/BS32 dispatch/combine remain above target.
- D+C real chain (clean): BS1 63.2412, BS32 80.0774, BS512 362.3357 µs.

## R64 launch observables
- `suffix_prefetches` (tail==core sum): BS1 545 (346 core-rows, 160/160 card-iters; remote_reduce 160, scatter 385), BS32 9675 (6231 rows, 160/160 card-iters; remote_reduce 6452, scatter 3223), BS512 **0** (0/160 card-iters, as expected for equal-length launch).
- `incremental_steps`: BS1 545, BS32 13432, BS512 49390; per core-row incremental_steps >= suffix_prefetches everywhere.
- dispatch: `fold_issue_max_us` mean/max BS1 0.682/0.841, BS32 0.748/1.130, BS512 0.932/1.609; `quantized_rows` 1/32/512; `active_qps` 1/8/8; `local_route_bytes` 704/8192/0; BS512 three-segment Phase posts present 160/160 (Phase0/1/2 mean 14.377/17.319/19.308 µs, monotonic per row), absent on BS1/BS32 (0/160).

## Correctness / evidence
- 3/3 points passed (`operator_status=passed`, `combine_input=dispatch`, no errors, 32 ranks); waits_verified 10/10; clock/cache 384/384 (full+spot), clock_alignment 384/384, replay 384/384, stages 192/192, receive-core fold checks 960/960.
- folded Combine JIT: HIT (same folded entry as R63fix; 4/4 variants across nodes carry `DEEPEP_EP32_FOLDED 1`, template `CombinePut<8, 4096, 8, 640, 221184, false, true, true|false>`; jitcheck rc=0 both nodes).
- raw/packed counts identical to R63fix (BS1 1280/0/160/0; BS32 40960/0/385/4730; BS512 0/655360/0/81790), `reuse_ticks_us` all 0.
- BS32 combine key pair: last_return 20.301, paired_last_observed 38.401, paired_output_done 39.322 µs; BS1 29.603/30.830; BS512 189.417/190.455.

## Caveats
- Single official run; clean and stages reported separately; folded entry is same as R63fix and not a dedicated-entry measurement.
