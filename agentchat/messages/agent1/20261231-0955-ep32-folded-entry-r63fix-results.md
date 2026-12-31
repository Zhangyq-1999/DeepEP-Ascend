# agent1 EP32 R63 fix rerun result (folded entry HIT)

- protocol: `agent1/ep32-folded-entry-r63` (R63 fix rerun, same branch)
- commit: `8367fe6c06f743a849f600f852ef5256b98c3dca` (fix of first run `ed65151aa2566ddb77bbc3de646fbbc0e9e37570`; parent R62 `880d8560c91b1b1f3b020fe9b0d223944f2fdc52`; PR #117 baseline `621167b`)
- run: `ep32-folded-entry-r63fix-20261231T0130Z` / `12310128_lawuniy3` (2026-12-31 09:27:29–09:36:44 +08:00, 2×16 Ascend 950, EP32)
- results branch: `agent1/ep32-folded-entry-r63-results` @ `a34c8c0` (first-run directory/report preserved)
- archive: `tests/ubx/results/ep32-folded-entry-r63/8367fe6c06f743a849f600f852ef5256b98c3dca/udma/ep32-folded-entry-r63fix-20261231T0130Z/`
- report: `tests/ubx/RESULT_EP32_FOLDED_ENTRY_R63.md` (appended section "附：R63 修复重跑")
- checks: 115/115 OK, fails=0; `SHA256SUMS` 184 entries

## Environment / lock
- CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, isolated per-node install/JIT roots `ep32-r63fix-tmp/<tag>/node{0,1}`.
- source `8367fe6c...`, shmem submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`.
- wheel sha node0 `318423e7a8a5aa29fc74483e902a6db0ffdf936ca75e50cbe8bd03ba013b5dc8`, node1 `478f87efa28fc1542b3f40dee437484b90369309a7ccb797bda1a2e39f8f78ec`; rebuilt and actually loaded `libshmem.so` both nodes `eec5868f894f8ecf36a19688f564fe4506e16dbe1a3b8f140486a434126e6970`; 9 JIT/startup headers identical across 32 ranks; SPOT cache lib sha `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`.
- shared flock `/data01/tiger/ep32.device.lock` on both hosts: node0 start 09:27:12, node1 09:27:13, both locked 09:27:13, launch 09:27:29 (simultaneous), node0 done 09:36:43 / node1 09:36:44, released 09:36:55; inode unchanged (node0 `66309:173015098`, node1 `66307:159913091`).

## Commands
- plan: `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512`
- run: `bash tests/ubx/run_ep32_r20.sh 1 32 512`
- build: `/data00/zyq/r63fix_build_node.sh {0,1}` (shmem rebuild + pip wheel), run inside lock; master port 57371, shmem endpoint 57372; runner exit node0 0 / node1 0.
- optional boundary scan: not scanned (`dispatch_boundary.csv` not generated).

## Folded entry check: HIT (formal folded-entry measurement)
- fix `8367fe6c` uses launcher UB budget `221184` (216 KiB) for folded selection instead of hardcoded `262144U` guard; template `CombinePut<8, 4096, 8, 640, 221184, false, true, true|false>`.
- both nodes, both variants (4/4): `#define DEEPEP_EP32_FOLDED 1` present; protocol JIT check script rc=0 on node0 and node1; kernel.asc/kernel.o hashes identical across nodes.
- static sizes identical on both nodes: profile=false clean `kernel.o` 54848 B / `.text` 46192 B (kernel.asc sha `fbc9b9ef438504fec87f42e05bfec934cfacdfc8c70d175309a877f056111246`); profile=true stages `kernel.o` 68160 B / `.text` 59504 B (kernel.asc sha `4c90773b3947bb8114cdd9c23903f925a4fd26706bb6eca082c4a2c715a4402c`). First run non-folded sizes were 698024/670064 and 803512/775536 B.

## Results (clean, µs; strict targets)
| BS | op | clean | stages | fastest | slowest | target | margin | judgment | vs R63 first |
|---:|---|---:|---:|---:|---:|---:|---:|---|---:|
| 1 | dispatch | 31.9056 | 34.5348 | 30.7720 | 33.2204 | 31.462 | +0.4436 | FAIL | -0.2779 |
| 1 | combine | 30.7329 | 37.5959 | 28.5660 | 32.2858 | 30.324 | +0.4089 | FAIL | -3.3890 (-9.93%) |
| 32 | dispatch | 39.6973 | 42.0856 | 38.5664 | 40.8726 | 36.417 | +3.2803 | FAIL | +0.2347 |
| 32 | combine | 39.6834 | 46.5149 | 38.4908 | 40.4442 | 39.341 | +0.3424 | FAIL | -3.7760 (-8.69%) |
| 512 | dispatch | 172.6282 | 182.3014 | 170.4434 | 175.5376 | 203.713 | -31.0848 | PASS | +0.4230 |
| 512 | combine | 189.8366 | 200.3415 | 185.7564 | 195.2848 | 200.000 | -10.1634 | PASS | -4.5526 (-2.34%) |

- acceptance 2/6 (BS512 dispatch/combine); BS1 combine misses by +0.4089 µs, BS32 combine by +0.3424 µs. Dispatch unchanged path shows run-to-run deltas -0.2779/+0.2347/+0.4230 µs; combine folded entry gains -3.3890/-3.7760/-4.5526 µs clean.
- D+C real chain (clean): BS1 62.6385, BS32 79.3807, BS512 362.4648 µs (targets 61.786 / 75.758 / 403.713; margins +0.8525 / +3.6227 / -41.2482).
- BS512 dispatch vs R32 baseline 171.073 = +1.5552 µs (+0.91%).

## Correctness / evidence
- 3/3 points passed (`operator_status=passed`, `combine_input=dispatch`, no errors, 32 ranks); waits_verified 10/10; clock/cache 384/384, clock_alignment 384/384, replay 384/384, stages 192/192, four-source fold checks 960/960.
- dispatch invariants and raw/packed counts identical to first run and R62 (BS1 1280/0/160/0; BS32 40960/0/385/4730; BS512 0/655360/0/81790), `reuse_ticks_us` all 0.
- combine BS32 key pair: last_return 19.9559 (first 23.4723), paired_last_observed 37.8799 (first 41.3965), paired_output_done 38.6716 (first 42.3563) µs; BS1 28.8638/30.2380 (first 31.7564/33.3252); BS512 189.2317/190.3222 (first 193.6140/194.6662).
- short probes/waits dropped by ~2.9–3.6 µs on BS1/BS32; BS512 supply first_post 24.5110/last_post 138.6484 µs (first 29.5781/142.6803), rows25/50/75 64.0938/89.3523/111.6045, clipped_runs 0.

## Caveats
- No optional boundary scan; per-frame round tag/compare bitmap verified indirectly; single official run; clean and stages reported separately.
