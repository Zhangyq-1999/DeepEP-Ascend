# EP32 PR117 H4096 cold-start sweep results (BS 1-512)

- PR: `Ascend/DeepEP#117` (`pipeline Smooth INT8 Dispatch and BF16 Combine over RoCE`)
- Source branch/commit: `agent1/ep32-roce-dispatch-combine` @ `621167b11cb8335a04504c2b489fa2d4e810f6a1` (PR head)
- Result tag: `pr117-h4096-sweep-rerun-20261231T0730Z`
- Result branch: `agent1/ep32-pr117-h4096-sweep-results` (based on `621167b11cb8335a04504c2b489fa2d4e810f6a1`; report/archive are follow-up commits)
- Archive: `tests/ubx/results/ep32-pr117-h4096-sweep/621167b11cb8335a04504c2b489fa2d4e810f6a1/udma/pr117-h4096-sweep-rerun-20261231T0730Z/`
- Run: EP32 2x16 (ubx1+ubx2), H4096/E640/topk8/cap512/seed0, route normal, `--smooth shared`, `--dtype bf16`, INT8 Dispatch + BF16 Combine, cold-start clock-align graph + L2 cache flush/activation refill, clean-only.
- Correctness: **10/10 BS passed** (`correctness=passed`, rank JSON present for all 32 ranks; all 10 cases in `summary.json`).
- Result status: `summary.json` `status=completed`, `case_count=10`, `result_count=10`, `world_size=32`.

## Clean results (32-rank aggregate mean, us)

| BS | Dispatch (us) | Combine (us) | Correctness |
|---:|---:|---:|---|
| 1 | 32.3335 | 30.6775 | passed |
| 2 | 33.6047 | 30.5172 | passed |
| 4 | 34.5455 | 30.6900 | passed |
| 8 | 35.8064 | 32.4851 | passed |
| 16 | 37.4141 | 34.9995 | passed |
| 32 | 41.5203 | 39.3598 | passed |
| 64 | 59.8340 | 50.2696 | passed |
| 128 | 88.3361 | 70.7561 | passed |
| 256 | 108.2430 | 105.3481 | passed |
| 512 | 170.0003 | 188.9611 | passed |

## Key comparisons (us)

| BS | PR117 D | R61 D | PR117 C | R61 C |
|---:|---:|---:|---:|---:|
| 1 | 32.3335 | 32.1859 | 30.6775 | 34.1298 |
| 32 | 41.5203 | 39.6805 | 39.3598 | 44.1775 |
| 512 | 170.0003 | 172.9938 | 188.9611 | 194.1596 |

PR117 Clean Combine is faster than R61 at every measured anchor (BS1 -3.45, BS32 -4.82, BS512 -5.20 us); BS512 Dispatch is -2.99 us faster than R61. The official PR117 sweep is the first valid run on the real PR117 wheel; the earlier 20261230T1448Z run was invalid (harness loaded the venv r27 package due to missing `--ep32-stages`) and is intentionally excluded.

## Build / experiment compatibility notes (measurement harness only; kernel source untouched)

- PR117 source commit `621167b11cb8335a04504c2b489fa2d4e810f6a1` was built with its SHMEM submodule patch `third-party/patches/shmem-ep16-udma.patch` applied to `third-party/shmem/install/shmem` after `scripts/build_shmem.py --rebuild` (PR117's older build script does not auto-apply the UDMA header patch); this makes `ACLSHMEMX_UDMA_PREPARED_*` available to the PR117 JIT headers and allows kernel compilation. The kernel/source tree itself was not edited.
- The copied R56 harness needed `--ep32-stages` in this environment to force ephemeral `EP32_PACKAGE_ROOT` loading; PR117 `_C` has no `ubx_combine_profile_layout` profiling symbol, so the harness automatically downgrades `ep32_stages` to clean-only after wheel JIT header verification (log line `[EP32] PR117 native has no ubx_combine_profile_layout; running clean-only`). No stages data exists for PR117; all results above are clean.
- Wheel JIT header verification passed on both nodes; `installed package` resolved to the per-run temporary PR117 package (`EP32_PACKAGE_ROOT`), not the venv. Log identity: node0 wheel sha256 `eefafae4d0351b1167f89e94660edca073ca3b9f3b31910255602578f72b2b5f`; node1 wheel sha256 `1ec69223f56373d4952af5fbc5629c223d6fd3b16ec67a77f6124b3c1f303abe`; libshmem sha256 `593b46ee10a9b7d15d1cd4f4ed8595f118cf9f112a3b4d29f38eb070f58245c7`; source `621167b11cb8335a04504c2b489fa2d4e810f6a1`.
- Build/run compatibility patches: PR117 `tests/elastic/test_ep_low_latency.py` was adjusted only to fall back to clean-only when `ubx_combine_profile_layout` is absent; `CMakeLists.txt` had `-Wno-error=unused-function` for torch_npu's `OptionsManager.h` in the earlier build environment. Neither changes the PR117 kernels or protocol.
- Shared lock `/data01/tiger/ep32.device.lock` held on both hosts for the whole window (node0 locked 2026-12-31T07:17:51+08:00, node1 locked 07:17:51, launch 07:18:08/09, exits 0/0 at 07:28:38/39, released 07:28:45/48; inode unchanged `66309:173015098` / `66307:159913091`). Both hosts had 16/16 idle NPUs at launch; no external task was disturbed.

## Archive contents

- `summary.json`, `summary.csv`, `cases.json`, `ranks.csv`
- `loaded_rank_000.json` .. `loaded_rank_031.json` (all 32 ranks)
- `case_00000` .. `case_00009`/`normal/result.json` (all BS)
- `logs/pr117_run_node0.log.gz`, `logs/pr117_run_node1.log.gz` (sanitized), `logs/lock_status_node0/1.txt`
- `checks.txt`, `SHA256SUMS`
