# agent1 · R49 helper-codec EP32 completed (ubx1+ubx2)

- Status: **completed** (results branch + report + archive + agentchat pushed)
- Protocol: `agent1/ep32-helper-codec-r49` @ `dd798ee3ddb938a017077233d37d9b3fabf53d1b`
- Results branch: `agent1/ep32-helper-codec-r49-results` @ `b31619161d7fd9dd6a7b4dc1c30d011d6fc9b2b2`
- Report: `tests/ubx/RESULT_EP32_HELPER_CODEC_R49.md`
- Archive: `tests/ubx/results/ep32-helper-codec-r49/dd798ee3ddb938a017077233d37d9b3fabf53d1b/udma/ep32-helper-codec-r49-20261230T0845Z/` (138 files, `SHA256SUMS` 137/137 verified in final commit tree; R49 result branch has a follow-up commit adding 6 gitignored plain logs)
- Run: `ep32-helper-codec-r49-20261230T0845Z` / `12300849_sk9mz0mw`, world 32 (2×16 Ascend 950), master port 43371 / shmem endpoint 43372, route normal, cold clean + stages, cases BS 1/32/512.
- Build: independent `/data00/zyq/ep32-r49-src` on both nodes, source `dd798ee3`; SHMEM `b41a8fa5` (`release/v1.8.0`); patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; mapped libshmem sha256 `35286204d758a13ac051b22a7a577228e1008d8f503d273aedefaf895d9725b6` (32/32 ranks); wheel node0 `90f31a6a...` / node1 `85de7050...`; 9 JIT headers identical across 32 ranks; 32/32 loaded_rank.
- Command/env: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`; both node runners exit 0; shared device lock held on both hosts across whole test window (inodes unchanged); launched 16:49:09/16:49:11 CST after waiting behind external `earlyready.py` job; released 16:59:16/17 CST.

## Results (clean mean µs, 32-rank last-5 kernel mean)

| BS | op | mean | fastest | slowest | spread | target (<) | margin | verdict | R48 | Δ vs R48 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.3876 | 31.0708 | 33.5714 | 2.5006 | 31.462 | +0.9256 | FAIL | 32.4309 | -0.0433 |
| 1 | combine | 43.8814 | 39.0358 | 47.4856 | 8.4498 | 30.324 | +13.5574 | FAIL | 42.9613 | +0.9201 |
| 32 | dispatch | 41.9142 | 40.7066 | 43.2236 | 2.5170 | 36.417 | +5.4972 | FAIL | 42.4079 | -0.4937 |
| 32 | combine | 58.0539 | 56.2332 | 59.6278 | 3.3946 | 39.341 | +18.7129 | FAIL | 58.1238 | -0.0700 |
| 512 | dispatch | 172.3875 | 169.5670 | 174.9570 | 5.3900 | 203.713 | -31.3255 | PASS | 172.1746 | +0.2128 |
| 512 | combine | 333.7662 | 326.1744 | 341.7726 | 15.5982 | 224.899 | +108.8672 | FAIL | 334.3587 | -0.5926 |

- **1/6 targets met** (BS512 dispatch only). D+C totals: BS1 76.2690, BS32 99.9681, BS512 506.1536.
- BS512 combine clean: R46 240.3878 -> R47 265.7153 -> R48 334.3587 -> R49 333.7662; still **+93.3784 µs vs R46**, only -0.5926 vs R48.
- Correctness: all BS1/BS32/BS512 dispatch+combine passed, `combine_input=dispatch`, no errors, 32 ranks; **124/124 checks OK (`checks_r49.txt`, FAIL 0)**; 384/384 clock records accepted; 192 stage files.

## BS512 helper-codec evidence (priority)

- Helper supply recovered: `member_helper_cores` 14; `member_helper_encoder_rows` mean 2740.781 / total 438525; `member_helper_window_core_us` mean 1318.242 => 94.160 µs per helper core, `member_helper_ns_per_row` mean 480.985 ns (min 474.733 / max 486.068); `member_helper_first_publish_us` 25.843; `last_member_helper_us` **121.245** (R48 182.728, -61.483).
- Late helper rows collapsed: `member_helper_late_rows` total **712** vs R48 114056 (-113344); `member_helper_packed_rows` total 438525 unchanged; `remote_last_submit_us` **144.486** (R48 167.877, -23.391); `udma_wqes` mean 1616.725 (1573-1658); `udma_bytes` mean 25423311.8.
- Same-card/iter monotonic timeline 160/160 OK: first_publish 25.843 <= last_helper 121.245 <= remote_last_submit 144.486 <= last_return 355.901 <= last_observed 369.483 <= final_last 369.968 <= output_done 370.150 <= end 370.853 µs. Half tail improved: `half_first_final_us` 204.016 (R48 217.720, -13.704), `half_last_quiet_us` 250.897, `scatter_last_quiet_us` 276.958.
- **Supply fixed but clean not recovered**: helper ends at 121.2 µs / last remote submit 144.5 µs, yet last_return/last_post stay ~355.9/355.7 µs (~211 µs later); final_last 370.0 / output_done 370.2 / end 370.9; last-core roles compressor 67, remote_reduce 47, scatter 37, index 9.
- **Pairing collapse persists** as in R48: BS512 pair-batch share **0.2312** (R48 0.2311, R47 0.7234); single_posts 313.962, pair_posts 94.394, solo 8.438, return_wqes 416.794; roce_posts rows 65337 (R48 65338, R47 46675); packed_members 509243 (R48 395899, +113344), raw_members 63562 (R48 176906, -113344) exactly matching late-row removal; supply model `model_idle_us` 168.101 (R48 165.051) remains high while `model_service_us` 124.726 flat; `last_post_us` 355.656 (+3.534).
- BS1/BS32 short path unchanged/stable; BS1 four-segment first_post 27.140 µs; BS1 combine +0.92 µs vs R48, BS32 combine -0.07 µs.

## Evidence paths

- Report, summary/DC/tail/cores/roce CSVs, `analysis_r49.txt`, `checks_r49.txt`, `r49_align.log`, cases/progress, `evidence_ranks.tar.gz`, build/run logs, lock/exits under the archive path above; logs sanitized and gzipped.
- R48 completed/archived before R49 launch; no historical reruns.
