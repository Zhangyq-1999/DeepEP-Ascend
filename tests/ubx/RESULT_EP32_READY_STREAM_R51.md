# EP32 R51 ready-stream result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-ready-stream-r51` @ `9157dec30670cca156615e870ce3c6aba14236f0` (`tests/ubx/PROTOCOL_EP32_READY_STREAM_R51.md`)
- Results branch: `agent1/ep32-ready-stream-r51-results`
- Report: `tests/ubx/RESULT_EP32_READY_STREAM_R51.md`
- Archive: `tests/ubx/results/ep32-ready-stream-r51/9157dec30670cca156615e870ce3c6aba14236f0/udma/ep32-ready-stream-r51-20261230T0950Z/` (`SHA256SUMS` 137 entries, 137/137 verified against git-tracked content)
- Run: tag `ep32-ready-stream-r51-20261230T0950Z`, run id `12300952__grs6mm9`, master port `44771` / shmem endpoint `44772` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs, source `9157dec30670cca156615e870ce3c6aba14236f0`, clean worktree):
  - SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0 on both nodes; mapped `libshmem.so` sha256 `3b8f02353c5d90e021864d4c4c7bf0c751ccf08a50cfa4e75a41a2f5a8229faf` (identical on both nodes and all 32 ranks; taken from the actually imported isolated package dirs, not the build tree)
  - wheel sha256 node0 `5660b4e1a336d5207acffbefeb11a38214fda0216a06217d3202434118d4c842` (ranks 0-15), node1 `e0c687733dd611dc45a0b351ecf780e24afc1a605d76ae833c11769d04ed0941` (ranks 16-31), each matched its own node's build
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in isolated per-node temp dirs (`/data00/zyq/ep32-r51-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r51_run_node.sh <0|1> ep32-ready-stream-r51-20261230T0950Z 44771` (shmem endpoint = MASTER_PORT+1)
  - shared `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole test window via non-detached `docker exec` block: node1 locked 17:51:22 CST, launched 17:52:05 CST; node0 locked 17:51:40 CST, launched 17:52:03 CST (2 s apart); both runners exit 0 at 18:02:26 CST (node0/node1 exit files = 0); locks released 18:02:50 / 18:02:45 CST
  - lock file inodes `66309:173015098` (node0) / `66307:159913091` (node1) unchanged before lock, at launch, and at release (`ino_changed=no`); lock file never modified; 16/16 NPU idle on both hosts before launch; no other test process was running on either host at start and none was killed or interrupted
  - BS1/BS32/BS512 clean+stages, route normal only, one initialization per run, order 1/32/512 on both nodes; no historical protocol re-run
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, H4096 E640 K8 cap 512, normal seed 0, BF16 input + Shared Smooth INT8 dispatch, BF16 combine, cold cache + activation refill, 56 AIV per rank, `SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R50 | Δ vs R50 | R49 | Δ vs R49 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1 | dispatch | 32.6823 | 30.9300 | 34.6898 | 3.7598 | 35.0245 | 31.462 | +1.2203 | FAIL | 32.1324 | +0.5499 | 32.3876 | +0.2947 |
| 1 | combine | 45.5865 | 39.0250 | 49.9038 | 10.8788 | 52.6555 | 30.324 | +15.2625 | FAIL | 43.9745 | +1.6120 | 43.8814 | +1.7051 |
| 32 | dispatch | 43.3411 | 42.1972 | 45.4446 | 3.2474 | 44.4829 | 36.417 | +6.9241 | FAIL | 42.4490 | +0.8921 | 41.9142 | +1.4269 |
| 32 | combine | 58.3370 | 55.7512 | 63.6532 | 7.9020 | 67.2173 | 39.341 | +18.9960 | FAIL | 58.8356 | -0.4986 | 58.0539 | +0.2831 |
| 512 | dispatch | 172.6572 | 169.3286 | 175.6124 | 6.2838 | 181.7452 | 203.713 | -31.0558 | PASS | 172.2034 | +0.4539 | 172.3875 | +0.2698 |
| 512 | combine | 257.3112 | 252.7234 | 262.7500 | 10.0266 | 289.1980 | 224.899 | +32.4122 | FAIL | 263.8713 | -6.5601 | 333.7662 | -76.4550 |

- **1/6 targets met** (only BS512 dispatch). Strict per-item clean 32-card mean; no netting dispatch against combine.
- D+C totals: BS1 78.2687 (R50 76.1069, R49 76.2690), BS32 101.6780 (R50 101.2846, R49 99.9681), BS512 429.9684 (R50 436.0746, R49 506.1536).
- **BS512 Combine vs history**: R46 `208c6798` 240.3878, R47 `25ba4eaa` 265.7153, R48 `9ffa707` 334.3587, R49 `dd798ee` 333.7662, R50 `85adf7f` 263.8713, R51 `9157dec` **257.3112**. R51 improves **-6.5601 µs vs R50** and **-76.4550 µs vs R49**, but is still **+16.9234 µs above R46** and **+32.4122 µs above the BS512 target**.
- BS1/BS32: dispatch +0.5499 / +0.8921 µs and combine +1.6120 / -0.4986 µs vs R50; short paths are slightly worse than R50 (BS1 combine +1.6 µs, BS32 dispatch +0.9 µs).

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result. No failure snapshots or diagnosis replays were produced.
- Coverage: 384/384 clock+cache records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192/192 stage files (32 ranks x 3 cases x 2 ops); **960/960 replay checks** (`waits_verified=10` per rank per BS per op; 3 BS x 32 ranks x 10 replays; dispatch four-source fold/route/length/FP32-weight/quantized/zero-coefficient checks and combine BF16 checks all passed in every replay).
- Expert config from `summary.json`/`cases.json`: E640, 20 experts per rank (640 / 32).
- Checks: **167/167 OK** (`checks_r51.txt`, `TOTAL 167 checks, FAIL 0`), including all R49/R50 retained checks plus R51 checks:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `directory_qps` 1/1/0; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `explicit_roce_quiets=0`; `local_route_bytes` constant (704/6656/0); BS512 three transport phases present on all 160 card-iterations (`rdma_phase0/1/2_post_us` mean 14.447/17.604/19.610 µs); dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true (96/96 files).
  - combine layout `(auto_roce, embedded_epoch, single_returns, short_probes, relay_pair_waves, return_pipeline, mixed_returns, remote_first, overlap_returns, return_supply)` all true (96/96 files); `single_returns` confirmed.
  - `pair_posts == 0` on all 480 card-iterations; `single_posts == owner_rows` on all 480; `return_wqes == owner_rows + solo_rows` on all 480; per-iteration totals match protocol table:
    - BS1: owner_rows 32, solo_rows 0, return_wqes 32, borrowed_rows 256 (8/card), mixed_owners 30, launch_rows 0, active_qps 1, same-card bytes 196608/iter.
    - BS32: owner_rows 1023, solo_rows 0, return_wqes 1023, mixed_owners 889, launch_rows 0, active_qps per iter 31 cards x 32 + 1 card x 31, same-card bytes 6287872/iter.
    - BS512: owner_rows 16088, solo_rows 270, solo_payload_bytes 2350080, mixed_owners 14090, launch_rows 10781, active_qps 32 every card, return_wqes 16358 every iter, same-card bytes 98844672/iter (constant across all 5 iterations).
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers {56:155, 55:5}, max_final_tokens 28-34; `return_runs_3=0`, `return_nonadjacent_runs=0`; BS1/BS32 `return_runs_2=0`; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` (extra link bytes 0 on BS512).
  - RoCE quiet timestamps blank; short-probe fields zero/blank on BS512; BS1/BS32 short-probe counts present on all 160 card-iterations with probe<=half<=owner order on every paired core; BS512 `member_helper_cores==14` every card-iter; `first_publish <= last_member_helper <= end` monotonic and full timeline monotonic on 160/160 rows.

## R51-specific analysis

### Small-BS directory QP and routing (BS1/BS32)

- BS1: 56 AIV, 1 active stripe QP on core 0 plus a separate directory QP on **core 15** (QP15); `directory_qps=1`, `paired_wqes=2` on cores {0, 15}, `paired_wire_bytes=5120`.
- BS32: 8 active QPs on cores 0-7 plus directory QP on core 15; `directory_qps=1`, `paired_wqes=9` on 9 cores (1 WQE each), `paired_wire_bytes=148992`.
- BS512: 8 active QPs cores 0-7 with 6 paired WQEs each (48 total), `directory_qps=0`, no directory route bytes (route/directory metadata 2048 B carried on cores 0-7 only); three transport phases kept.
- Dispatch timing means (µs): BS1/32/512 `route_first_post_us` 4.540/4.870/11.168, `paired_route_seen_us` 18.625/19.549/27.518, `pair_count_forward_us` 18.841/19.782/27.734, `receive_count_end_us` 23.947/24.584/33.680, `end_us` 32.098/41.545/178.810, `fold_issue_max_us` 1.141/1.351/0.985; BS512 `paired_first_arrive_us` 33.095, `paired_last_arrive_us` 136.199.

### Single-row combine returns (BS512)

- `pair_posts=0` everywhere: gather sends each ready token directly (no pairing); `single_posts=owner_rows=502.750`/card-iter; `return_wqes=511.188`/card-iter (whole run 16358/iter), vs R50 281.400 and R49 416.794.
- Rows/payload: `combined_payload_bytes` mean 3,162,336 B/card-iter; `return_bytes` mean 3,088,896 B (framed compression vs R50 3,118,029 B; same-card total 98,844,672 B/iter); total posted rows 80440 (unchanged); posts 80440 (R50 43674, R49 65337); `roce_posts` rows=1 on **all 80440** posts; clipped nonzero 0.
- Per-post cost BS512: `prepare_us` 4.032 (R50 6.714, R49 5.334), `issue_us` 1.181 (R50 1.368), `codec_stall_us` 0.430 (R50 0.335); rows=1 so per-row equals per-post.
- BS1/BS32: 160/5115 posts, all rows=1; prepare 5.548/3.068, issue 3.341/2.330, codec 0.026/0.234; payload totals 983,040 B / 31,439,360 B.

### Half-relay pair batches and downstream accounting (BS512)

- `relay_frame_rows` = **15116** each of the 5 iterations (whole-run 75580, mean 472.375/card-iter), same as R50.
- `relay_pair_batches` (half-region two-row consecutive processing, separate from cross-host single-row WRITE) per iter **4166 / 4228 / 4277 / 4221 / 4228** (whole-run total **21120**, mean 132.000/card-iter); active core rows 5103 (all `remote_reduce`), mean 4.139 pairs/core-iter; `relay_pair_waves` valid 8-bit masks with `popcount == relay_pair_batches` per row and sum 21120 per run; per-wave core-level instances W0 874, W1 2249, W2 2067, W3 3061, W4 3096, W5 2935, W6 3348, W7 3490.
- `roce_supply`: `relay_pairs_merged = 0`, `relay_pairs_split` per iter 4166/4228/4277/4221/4228 (total **21120**) == upstream `relay_pair_batches` on every iteration.
- `roce_posts`: `from_relay_pair=1` posts 42240 == 2 x split pairs (each split pair posts two single-row WRITEs); `from_relay_pair=0` posts 38200; matching by (iteration, sender rank XOR 8, QP core, wave) against upstream masks: **80440/80440 matched, 0 mismatched**.
- BS1/BS32: no relay frames, no relay pairs, no downstream relay posts.

### W0-W7 post structure (BS512, whole run, 160 card-iterations)

| wave | single posts | pair posts | first post mean µs | last post mean µs |
|:---|---:|---:|---:|---:|
| W0 | 10050 | 0 | 89.710 | 178.193 |
| W1 | 10065 | 0 | 94.450 | 196.881 |
| W2 | 10055 | 0 | 128.938 | 198.780 |
| W3 | 10040 | 0 | 151.641 | 218.620 |
| W4 | 10085 | 0 | 174.061 | 231.100 |
| W5 | 10010 | 0 | 195.992 | 244.913 |
| W6 | 10060 | 0 | 215.041 | 259.217 |
| W7 | 10075 | 0 | 228.859 | 271.617 |

- Prime QP first posts (qp 0-7, 1280 card-iter QPs) are all single-row, as required.

### Lookahead / prefetch / helper supply (BS512)

- Per card-iteration means (tail): `owner_prefetches` 512.263, `relay_prefetches` 464.031, `prefetch_ready` 596.500, `lookahead_windows` 240.756 (sum 38521), `lookahead_hits` 112.269 (sum 17963); both `hits <= windows` and `prefetch_ready <= owner + relay` hold on every card-iteration.
- Per-core (`remote_reduce` role, 5120 core-iterations): `owner_prefetches` 16.0, `relay_prefetches` 14.5, `prefetch_ready` 18.6, `lookahead_windows` 7.5, `lookahead_hits` 3.5 (x32 cards equals the tail means above); `relay_pair_batches` 4.1.
- `late_helper_rows` (single column = `member_helper_late_rows` + `remote_helper_late`): mean 3.888/card-iter, whole-run total **622** (member late 356, remote late 266), max 96; `member_helper_late_rows >= remote_helper_late` on every row. `member_helper_encoder_rows == member_helper_packed_rows` = 438,525 total (2740.781/card-iter, unchanged vs R49/R50); `remote_helper_candidates == packed + late` = 1563.906/card-iter.
- `member_helper_cores` 14; `member_helper_window_core_us` 1336.536 (=95.467 µs per helper core); `member_helper_ns_per_row` 487.655 (R50 476.912, +10.743 ns/row); `member_helper_first_publish_us` 24.286 (R50 24.381); `last_member_helper_us` 122.093 (R50 119.556); `remote_last_submit_us` 143.667; `udma_wqes` 1614.213; `udma_bytes` mean 25,418,777 B; `first_relay_frame_us` 50.726 (R50 58.860, -8.134), i.e. +35.585 µs after `combined_first_us` 15.140 (R50 +44.064).

### Tail recovery and remaining bottleneck (BS512)

- `combine_tail` R50 -> R51 (µs): `first_return_us` 65.210 -> **58.785 (-6.425)**, `last_return_us` 257.276 -> **248.636 (-8.640)**, `last_observed_us` 278.310 -> 273.344 (-4.966), `final_first_us` 117.405 -> 119.715 (+2.310), `final_last_us` 283.722 -> 280.257 (-3.465), `output_done_us` 284.642 -> 281.191 (-3.451), `end_us` 284.836 -> 281.379 (-3.457), `combined_first_us` 14.796 -> 15.140 (+0.344), `combined_last_us` 257.276 -> 248.636.
- Timeline monotonic on 160/160 card-iterations: first_publish 24.286 <= last_member_helper 122.093 <= remote_last_submit 143.667 <= last_return 248.636 <= last_observed 273.344 <= final_last 280.257 <= output_done 281.191 <= end 281.379 µs. Last-role counts: compressor 39, remote_reduce 95, scatter 26.
- Supply model R50 -> R51 (BS512 means, µs): `first_post_us` 64.689 -> **58.394 (-6.295)**, `last_post_us` 257.089 -> **248.476 (-8.613)**, `all_active_started_us` 92.453 -> 118.970 (+26.517), `rows25/50/75_post_us` 126.696/176.854/222.215 -> **115.302/163.738/206.623** (-11.394/-13.116/-15.592), `payload25/50/75` 124.910/175.973/221.808 -> 115.302/163.738/206.623, `max_card_post_gap_us` 6.505 -> **5.107**, `model_service_us` 124.721 -> 123.556, `model_idle_us` 68.764 -> **66.808**, `model_max_idle_us` 5.836 -> 4.780, `idle_overlap_next_prep_us` 16.887 -> 9.532, `idle_overlap_next_issue_us` 51.429 -> 56.933, `prep_core_us` 1832.674 -> 2026.974 (+194.300), `issue_core_us` 373.389 -> 593.499 (+220.110), `codec_stall_core_us` 91.549 -> 216.299 (+124.750).
- Interpretation: removing return pairing raises WQE count from 9,034 to 16,358 per iteration (+81%), directly raising `issue_core_us` and `codec_stall_core_us`, but single-row posting plus earlier first relay frame (50.7 vs 58.9 µs) and cheaper per-post preparation (4.03 vs 6.71 µs) brings `first_post`/`last_post`/`rows25-75` forward 6-16 µs and shaves 3.5 µs off the kernel tail. The last return is still at 248.6 µs, with `model_idle_us` 66.8 µs and `last_return - remote_last_submit` ~105.0 µs, and clean 257.3112 is still +32.4122 µs above target.

## BS1/BS32 short paths

- BS1 short means (µs): polls 19.281, inputs 31.219, forwarded 0.438, prefetches 0, first_probe 6.616, owner_ready 20.542, half_ready 20.669; core paired probe->owner_ready 13.920, probe->half_ready 14.039, half->owner_ready 0.085 (160 pairs, 155 with half). BS1 gather_cores 2, borrowed_senders 8.
- BS32 short means: polls 261.606, inputs 507.125, forwarded 7.156, prefetches 76.594, first_probe 10.663, owner_ready 21.292, half_ready 26.539; core paired probe->owner_ready 20.809, probe->half_ready 21.285, half->owner_ready 0.133 (5115 pairs, 4775 with half).
- BS1/BS32 combine tail R50 -> R51 (µs): BS1 first_return 27.224 -> 29.852, last_return 27.301 -> 29.861, last_observed 40.038 -> 42.498, final_last 41.713 -> 44.593, output_done 42.012 -> 44.726, end 42.282 -> 44.996; BS32 first_return 30.114 -> 30.927, last_return 40.389 -> 43.746, last_observed 56.808 -> 57.852, final_last 57.515 -> 58.684, output_done 57.917 -> 59.184, end 58.183 -> 59.450. Short-path structure passes; both small-BS combines regressed ~1-3.5 µs vs R50, consistent with the R51 single-row return path and framed small-BS row framing.
- Witness counters (`witness_sent/received/escapes`) are 0 on all BS in R51 tail output (R50 had 280/9033 per iter for BS1/BS32): the R51 `single_returns` layout no longer emits the witness protocol rows, so only the schema presence and sent==received (0==0) are verifiable this round; no witness-based escape guarantee is claimed.

## Exit logs

- Both runners exit 0 (`logs/exits_node0.txt` = 0, `logs/exits_node1.txt` = 0); no Traceback / AssertionError in either run log; logs sanitized and gzipped in the archive. No attempt failures this round.

## Reproduction notes

- Rebuild both nodes from protocol commit `9157dec30670cca156615e870ce3c6aba14236f0` (submodule init, `build_shmem.py --rebuild`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1) while holding `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window (non-detached `docker exec` blocks the node runner; do not release after launching). Never modify the lock file. Require 16/16 NPU idle on both hosts at GO and launch both nodes within <=10 s (this round 2 s).
- Regenerate tables with `tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r51_summary.csv` and run `analysis_r51.txt` / `checks_r51.txt` (167/167 expected) on the merged 32-rank run directory. R50 comparison uses archived R50 merged data (`12300923_0rvstfxr`), R49 comparison uses archived `12300849_sk9mz0mw`, R46/R47 reference values are from earlier reports.
