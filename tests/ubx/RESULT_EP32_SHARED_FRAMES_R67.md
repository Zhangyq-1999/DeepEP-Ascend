# Result — EP32 Shared Frames R67 Dispatch (fix retest, BS32/64/128)

## Summary

- Protocol doc: `tests/ubx/PROTOCOL_EP32_SHARED_FRAMES_R67.md`
- Source branch: `agent1/ep32-shared-frames-r67`
- Tested fix commit: `4e02a91dbc773a0b6a597d19e551aceebb1ded5a` (`fix(ep32): keep SIMT from overwriting R67 receive map during DMA`)
- Previous failed R67 commit (retained in history): `2609016286dbf01072e3d607afa15c0cb552cf74`
- Result branch: `agent1/ep32-shared-frames-r67-results`
- Run ID / tag: `r67-dispatch-4e02a91-20261231T1440Z`
- Status: **completed** — dispatch correctness passed 3/3; **dispatch-only** requested (Combine not run in this queue)
- Result archive: `tests/ubx/results/ep32-shared-frames-r67/4e02a91dbc773a0b6a597d19e551aceebb1ded5a/udma/r67-dispatch-4e02a91-20261231T1440Z/`

## Result at a glance

All timings are cold-cache, clean-only, graph clock-align, pooled rank tail samples (5 samples/rank, 10 replay iterations, 32 ranks). Target and R66 values are from the protocol and the R66 dispatch result report.

| Case | BS | Operation | Correctness | Clean mean (µs) | Target (µs) | Δ vs target (µs) | Fastest–slowest rank spread (µs) | R66 clean (µs) | Δ vs R66 (µs) |
|---:|---:|---|---|---:|---:|---:|---:|---:|---:|
| 0 | 32 | dispatch | passed | 46.253 | <36.417 | +9.836 | 1.708 | 45.484 | +0.769 |
| 1 | 64 | dispatch | passed | 54.033 | <43.988 | +10.045 | 3.230 | 58.112 | −4.079 |
| 2 | 128 | dispatch | passed | 79.066 | <62.450 | +16.616 | 6.858 | 83.669 | −4.603 |

Stage-instrumented reference measurements (same run, not used for clean acceptance):

| BS | Stages mean (µs) | Fastest–slowest spread (µs) |
|---:|---:|---:|
| 32 | 51.705 | 2.366 |
| 64 | 58.459 | 3.146 |
| 128 | 82.723 | 4.779 |

**Acceptance note:** the 3 clean dispatch measurements are all above the protocol’s six-item acceptance targets (`all_meet_targets=false`). Combine was not run in this dispatch-only queue, so D+C acceptance and Combine targets were not evaluated. BS32 is 0.769 µs slower than R66 clean, while BS64/BS128 improved by 4.079/4.603 µs.

## Fix verification

- Previous attempt `2609016` failed before any performance result at BS32 `dispatch.check` with device error `507035` / `errcode 95` (MTE invalid GM address / cross-device timeout) on all ranks. That failure archive remains at `tests/ubx/results/ep32-shared-frames-r67/2609016286dbf01072e3d607afa15c0cb552cf74/udma/r67-dispatch-2609016-20261231/`.
- The retest at `4e02a91` passed dispatch precision checks on all 3 batch sizes and produced clean and stages results without device errors.

## Environment and build verification

- Topology: EP32, 2×16 devices (`ubx1` + `ubx2`), Ascend 950
- CANN: `9.2.T101`
- SHMEM submodule: `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- SHMEM patch SHA256: `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- Wheel SHA256 node0: `426aa6af0e81bb8de405633b7db3e6e19636858de96eb8606781c0f9faa471e1`
- Wheel SHA256 node1: `d821e0d188401c84fbc5068999513329d0f550033fa2e48eebd0724b2d426597`
- `libshmem.so` SHA256 (actual loaded): `2ef39e991ccbf0ca95bad8cd82b77805541a3cdfbb9a1b99d7e408e1c33eb2a8`
- JIT headers: 9 headers per node, node0/node1 identical (`true`), recorded in `jit_headers.json` and `loaded_rank_*.json`
- Wheel JIT header identity verified on both nodes before loading the test overlay
- Cold-start cache protocol: `tilexr-graph-wait-table-v1`; cache library `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`; L2 read/D2D/CMO + activation refill + 64 KiB ICache NOP + clock wait before target kernel

## Lock and timing

Shared device lock: `/data01/tiger/ep32.device.lock` (paired nodes; inode unchanged before/after).

| Node | Start queued | Locked (final) | Launched | Node done | Released |
|---|---|---|---|---|---|
| node0 (ubx1) | 14:39:41 | 14:41:17 | 14:41:31 | 14:48:29 (rc=0) | 14:48:38 |
| node1 (ubx2) | 14:39:41 | 14:41:19 | 14:41:34 | 14:48:29 (rc=0) | 14:48:39 |

The lock was held only for this run and released cleanly with `ino_changed=no`.

## Archive contents

The archive under `tests/ubx/results/ep32-shared-frames-r67/4e02a91dbc773a0b6a597d19e551aceebb1ded5a/udma/r67-dispatch-4e02a91-20261231T1440Z/` contains:

- `summary.json` (harness summary), `summary.csv`, `ranks.csv`, `cases.json`
- `r67_summary.csv` (6 rows: clean+stages for BS32/64/128), `iterations.csv` (60 rows), `dispatch_cores.csv` (26880 rows), `dispatch_tail.csv` (480 rows), `dispatch_boundary.csv` (3 rows)
- `archive_summary.json`, `archive_summary.csv`, `run_manifest.json`, `checks.txt`, `jit_headers.json`
- all 3 `case_*/normal/result.json` and `dispatch_result.json`
- all 32 `loaded_rank_*.json`; all 96 `case_*/normal/progress_rank_*.jsonl`
- compressed node runner logs, build/shmem logs, and both lock status files under `logs/`
- `.gitattributes` (`* -text -eol`) and `SHA256SUMS`

Combine was not requested for this dispatch-only run, so `combine_result.json`, Combine tables, and `dc_total.csv` are intentionally absent.
