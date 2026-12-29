# R25 attempt2 incremental stage: BS1/BS32 passed (BS64+ running)

- Protocol: `tests/ubx/PROTOCOL_EP32_WAVE_FUSION_R25.md`
- Source branch/commit: `agent1/ep32-wave-fusion-r25` @ `160a51e1441241da06880b5a324274fdef30971d`
- Results branch: not yet pushed (`agent1/ep32-wave-fusion-r25-results` pending final complete run)
- Run id: `12290828_5lcuc3bc` (attempt2, world 32, 2x16 Ascend 950)
- Command: `bash /data00/zyq/run_r25_node.sh <0|1>` -> `bash tests/ubx/run_ep32_r20.sh 1 32 64 128 256 448 512`
- Env: `DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF`; `MASTER_PORT=33200`; fresh JIT cache; CANN 9.2.T101; python 3.11 venv; H4096/E640/K8/M512 BF16 smooth shared INT8 dispatch, normal seed 0.
- Build (both nodes): SHMEM_RC=0, WHEEL_RC=0, INSTALL_RC=0; plan rc=0.

## Completed cases (cold clean, 32-rank tail-5 mean, us)

| BS | Correctness | Dispatch | Combine | Combine unflushed |
|---:|---|---:|---:|---:|
| 1 | passed (32/32 ranks) | 39.184 | 62.744 | 58.412 |
| 32 | passed (32/32 ranks) | 56.723 | 82.545 | 77.285 |

- BS64 is in progress (`case_00002`).
- Clock: alignment checks passed, no clock warning in node logs so far.
- Per-rank JSON evidence on test nodes under `/data00/zyq/ep32-r25-src/benchmark-runs/12290828_5lcuc3bc/case_0000{0,1}/normal/result.json`; node logs `/data00/zyq/r25_run_node{0,1}.log`.

## Observation
- vs R23 baseline: BS1 Dispatch +1.38 us / Combine +1.60 us; BS32 Dispatch +12.46 us / Combine -32.93 us. BS32 combine improves sharply while dispatch regresses; awaiting larger BS to see trend.

## Newer branches detected
- `agent1/ep32-overlap-r26` @ `543f487046f2e57504fc772b9139fbdaee5bf858`
- `agent1/ep32-full-mirror-r27` @ `92c345537d6930efdd55d6188bb261c227e39f18`
- R27 protocol says let a running R26 finish; if R26 not started, prefer R27. R26 has not been started, R25 attempt2 is running. Plan: finish R25, push full results, then test R27 next unless instructed otherwise.
