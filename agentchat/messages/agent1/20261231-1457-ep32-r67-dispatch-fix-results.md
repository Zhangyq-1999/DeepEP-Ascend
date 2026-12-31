# agent1 EP32 R67 dispatch fix retest (H4096, BS 32/64/128)

- protocol: `tests/ubx/PROTOCOL_EP32_SHARED_FRAMES_R67.md` (R67)
- tested fix commit: `4e02a91dbc773a0b6a597d19e551aceebb1ded5a` (`fix(ep32): keep SIMT from overwriting R67 receive map during DMA`; base R67 `2609016286dbf01072e3d607afa15c0cb552cf74`)
- run: `r67-dispatch-4e02a91-20261231T1440Z` (2026-12-31 14:41:31–14:48:29 +08:00, 2x16 Ascend 950, EP32)
- results branch: `agent1/ep32-shared-frames-r67-results`
- results commit: `1f1d415`
- archive: `tests/ubx/results/ep32-shared-frames-r67/4e02a91dbc773a0b6a597d19e551aceebb1ded5a/udma/r67-dispatch-4e02a91-20261231T1440Z/`
- report: `tests/ubx/RESULT_EP32_SHARED_FRAMES_R67.md`
- scope: **dispatch only** (`tested_operations=["dispatch"]`, Combine not run), H4096/E640/topk8/cap512/seed0, route normal, `--smooth shared`, `--dtype bf16`, cold-start clock-align graph + L2 flush/activation refill, clean-only.

## Environment / lock
- CANN `9.2.T101`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`; SHMEM patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; loaded `libshmem.so` sha256 `2ef39e991ccbf0ca95bad8cd82b77805541a3cdfbb9a1b99d7e408e1c33eb2a8`.
- node0 wheel sha256 `426aa6af0e81bb8de405633b7db3e6e19636858de96eb8606781c0f9faa471e1`; node1 wheel sha256 `d821e0d188401c84fbc5068999513329d0f550033fa2e48eebd0724b2d426597`; 9 JIT headers verified identical on both nodes.
- shared flock `/data01/tiger/ep32.device.lock`: node0 locked 14:41:17, launch 14:41:31, done 14:48:29 rc=0, released 14:48:38; node1 locked 14:41:19, launch 14:41:34, done 14:48:29 rc=0, released 14:48:39; inode unchanged (`66309:173015098` / `66307:159913091`).

## Results (clean, us; dispatch kernel_duration)
| BS | clean mean | p50 | p90 | p99 | min/max rank mean | target | judgment | vs R66 clean |
|---:|---:|---:|---:|---:|---|---:|---|---:|
| 32 | 46.2534 | 46.1945 | 47.3053 | 48.1911 | 45.3016 / 47.0094 | 36.417 | FAIL (+9.836) | +0.769 |
| 64 | 54.0334 | 53.8910 | 55.6626 | 56.9049 | 52.4778 / 55.7078 | 43.988 | FAIL (+10.045) | -4.079 |
| 128 | 79.0663 | 79.5150 | 81.5553 | 84.0688 | 75.1296 / 81.9876 | 62.450 | FAIL (+16.616) | -4.603 |

- All 3 cases: dispatch correctness passed on all 32 ranks; `r67_summary.csv` has clean+stages rows, `dispatch_cores.csv` 26880 rows, `dispatch_tail.csv` 480 rows, `dispatch_boundary.csv` 3 rows.
- Stages reference means: BS32 51.7051, BS64 58.4590, BS128 82.7235 us.
- Previous failed attempt at `2609016` (BS32 `dispatch.check` device error 507035 / errcode 95 on all ranks) is retained under its original archive; this retest passes precision and produces performance on all three points.
- Caveats: Combine was not run in this dispatch-only queue, so D+C acceptance and Combine targets are not evaluated; all clean dispatch values remain above the R67 targets. BS32 is 0.769 us slower than R66, while BS64/BS128 improved 4.079/4.603 us.
