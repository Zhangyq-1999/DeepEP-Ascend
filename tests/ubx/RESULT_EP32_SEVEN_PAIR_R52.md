# EP32 R52 seven-pair result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-seven-pair-r52` @ `6a1d568919de4867faa0bbbc4c8324b6d1c9e1a1` (`tests/ubx/PROTOCOL_EP32_SEVEN_PAIR_R52.md`)
- Results branch: `agent1/ep32-seven-pair-r52-results`
- Report: `tests/ubx/RESULT_EP32_SEVEN_PAIR_R52.md`
- Archive: `tests/ubx/results/ep32-seven-pair-r52/6a1d568919de4867faa0bbbc4c8324b6d1c9e1a1/udma/ep32-seven-pair-r52-20261230T1030Z/` (`SHA256SUMS` verified against git-tracked content)
- Run: tag `ep32-seven-pair-r52-20261230T1030Z`, run id `12301030_pime27lp`, master port `45771` / shmem endpoint `45772` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs, source `6a1d568919de4867faa0bbbc4c8324b6d1c9e1a1`, clean worktree):
  - SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0 on both nodes; mapped `libshmem.so` sha256 `11b0f2b6b602fa24cf01804bd7a4c8aeba9cefb4919bd1711b3de6df035f1a1b` (identical on both nodes and all 32 ranks; taken from the actually imported isolated package dirs, not the build tree)
  - wheel sha256 node0 `2491433519c631d994153af76191ad76c1ac7780e513903426744c065eef4156` (ranks 0-15), node1 `ab2a789bed8878eb7004715e3f4d63db558937806fa45fbe50d7c6c943cac3a5` (ranks 16-31), each matched its own node's build
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in isolated per-node temp dirs (`/data00/zyq/ep32-r52-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r52_run_node.sh <0|1> ep32-seven-pair-r52-20261230T1030Z 45771` (shmem endpoint = MASTER_PORT+1)
  - shared `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole test window via non-detached `docker exec` block: node0 locked 18:29:02 CST, node1 locked 18:29:01 CST; both launched 18:29:38 CST (0 s apart); both runners exit 0 at 18:40:57 / 18:40:58 CST (node0/node1 exit files = 0); locks released 18:41:15 / 18:41:16 CST
  - lock file inodes `66309:173015098` (node0) / `66307:159913091` (node1) unchanged before lock, at launch, and at release (`ino_changed=no`); lock file never modified; 16/16 NPU idle on both hosts before launch; no other test process was running on either host at start and none was killed or interrupted
  - BS1/BS32/BS512 clean+stages, route normal only, one initialization per run, order 1/32/512 on both nodes; no historical protocol re-run
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, H4096 E640 K8 cap 512, normal seed 0, BF16 input + Shared Smooth INT8 dispatch, BF16 combine, cold cache + activation refill, 56 AIV per rank, `SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R51 | Δ vs R51 | R50 | Δ vs R50 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1 | dispatch | 32.7777 | 31.3292 | 34.2558 | 2.9266 | 34.9960 | 31.462 | +1.3157 | FAIL | 32.6823 | +0.0954 | 32.1324 | +0.6453 |
| 1 | combine | 45.8967 | 40.3100 | 49.6652 | 9.3552 | 54.0581 | 30.324 | +15.5727 | FAIL | 45.5865 | +0.3102 | 43.9745 | +1.9221 |
| 32 | dispatch | 43.2530 | 42.1088 | 44.7158 | 2.6070 | 44.8633 | 36.417 | +6.8360 | FAIL | 43.3411 | -0.0880 | 42.4490 | +0.8040 |
| 32 | combine | 58.2165 | 56.2228 | 62.6188 | 6.3960 | 66.6733 | 39.341 | +18.8755 | FAIL | 58.3370 | -0.1204 | 58.8356 | -0.6190 |
| 512 | dispatch | 172.4573 | 169.4030 | 176.9774 | 7.5744 | 181.4704 | 203.713 | -31.2557 | PASS | 172.6572 | -0.1999 | 172.2034 | +0.2540 |
| 512 | combine | 255.2666 | 250.2404 | 260.5758 | 10.3354 | 282.5087 | 224.899 | +30.3676 | FAIL | 257.3112 | -2.0446 | 263.8713 | -8.6046 |

- **1/6 targets met** (only BS512 dispatch). Strict per-item clean 32-card mean; no netting dispatch against combine.
- D+C totals: BS1 78.6744 (R51 78.2687, R50 76.1069), BS32 101.4696 (R51 101.6780, R50 101.2846), BS512 427.7239 (R51 429.9684, R50 436.0746).
- **BS512 Combine vs history**: R46 `208c6798` 240.3878, R47 `25ba4eaa` 265.7153, R48 `9ffa707` 334.3587, R49 `dd798ee` 333.7662, R50 `85adf7f` 263.8713, R51 `9157dec` 257.3112, R52 `6a1d568` **255.2666**. R52 improves **-2.0446 µs vs R51** and **-8.6046 µs vs R50**, but is still **+14.8788 µs above R46** and **+30.3676 µs above the BS512 target**.
- BS1/BS32: dispatch +0.0954 / -0.0880 µs and combine +0.3102 / -0.1204 µs vs R51; small-BS combines are essentially flat vs R51 but still ~1.6 / 2.0 µs above R50.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result. No failure snapshots or diagnosis replays were produced.
- Coverage: 384/384 clock+cache records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192/192 stage files (32 ranks x 3 cases x 2 ops); `waits_verified=10` and `profiled_replay=0` for all 3 BS x 2 ops across all 32-rank results (960/960 rank-wait units = 3 BS x 32 ranks x 10 waits); dispatch four-source fold/route/length/FP32-weight/quantized/zero-coefficient checks and combine BF16 checks all passed in every replay.
- Expert config from `summary.json`/`cases.json`: E640, 20 experts per rank (640 / 32).
- Checks: **177/177 OK** (`checks_r52.txt`, `TOTAL 177 checks, FAIL 0`), including all R50/R51 retained checks plus R52 checks:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `directory_qps` 1/1/0; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `explicit_roce_quiets=0`; `local_route_bytes` constant (704/6656/0); BS512 three transport phases present on all 160 card-iterations (`rdma_phase0/1/2_post_us` mean 14.459/17.569/19.588 µs); dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true (96/96 files).
  - combine layout `(auto_roce, embedded_epoch, single_returns, short_probes, relay_pair_waves, return_pipeline, mixed_returns, remote_first, overlap_returns, return_supply)` = `(true, true, null, true, true, true, true, true, true, true)` on 96/96 files; R52 replaces R51's `single_returns` layout flag with `relay_pair_waves` and the paired-return path (see `pair_posts` below).
  - `single_posts + 2*pair_posts == owner_rows` on all 480 card-iterations; `return_wqes == single_posts + pair_posts + solo_rows` on all 480; `pair_posts == 0` on all 160 BS1 / 160 BS32 card-iterations and `>0` on all 160 BS512 rows; per-iteration totals match protocol table:
    - BS1: owner_rows 32, solo_rows 0, return_wqes 32, borrowed_rows 256 (8/card), mixed_owners 30, launch_rows 0, active_qps 1, same-card bytes 196608/iter.
    - BS32: owner_rows 1023, solo_rows 0, return_wqes 1023, mixed_owners 889, launch_rows 0, active_qps per iter 31 cards x 32 + 1 card x 31, same-card bytes 6287872/iter.
    - BS512: owner_rows 16088, solo_rows 270, solo_payload_bytes 2350080, mixed_owners 14090, launch_rows 10781, active_qps 32 every card, same-card bytes 98844672/iter; `single_posts` per iter 5496/5728/5528/5716/5500, `pair_posts` per iter 5296/5180/5280/5186/5294, `return_wqes` per iter 11062/11178/11078/11172/11064, `return_wqes + pair_posts == 16358` every iter.
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers {56: 160/160}, max_final_tokens 28-32; `return_runs_3=0`, `return_nonadjacent_runs=0`; BS1/BS32 `return_runs_2=0`; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` (extra link bytes 0 on BS512).
  - RoCE quiet timestamps blank; short-probe fields zero/blank on BS512; BS1/BS32 short-probe counts present on all 160 card-iterations with probe<=half<=owner order on every paired core; BS512 `member_helper_cores==14` every card-iter; `first_publish <= last_member_helper <= end` monotonic and full timeline monotonic on 160/160 rows.

## R52-specific analysis

### Small-BS directory QP and routing (BS1/BS32)

- BS1: 56 AIV, 1 active stripe QP on core 0 plus a separate directory QP on **core 15**; `directory_qps=1`, `paired_wqes=2` on cores {0, 15}, `paired_wire_bytes=5120`.
- BS32: 8 active QPs on cores 0-7 plus directory QP on core 15; `directory_qps=1`, `paired_wqes=9` on 9 cores (1 WQE each), `paired_wire_bytes=148992`.
- BS512: 8 active QPs cores 0-7 with 6 paired WQEs each (48 total), `directory_qps=0`, no directory route bytes (route/directory metadata 2048 B carried on cores 0-7 only); three transport phases kept.
- Dispatch timing means (µs): BS1/32/512 `route_first_post_us` 4.535/4.918/11.106, `paired_route_seen_us` 18.635/19.593/27.459, `pair_count_forward_us` 18.848/19.825/27.675, `receive_count_end_us` 23.993/24.704/33.709, `end_us` 32.054/41.964/178.560, `fold_issue_max_us` 1.150/1.367/0.942; BS512 `paired_first_arrive_us` 33.025, `paired_last_arrive_us` 136.450.

### Paired two-row combine returns (BS512)

- `pair_posts > 0` only on BS512: whole-run posts 54204 = 27968 single-row + 26236 pair-row; per card-iter mean `single_posts` 174.800, `pair_posts` 163.975, `return_wqes` 347.212 (R51 511.188 all single; R50 281.400 with 229.787 pair); `pair_posts` equals the number of rows=2 posts in `roce_posts` (26236) and `single_posts` equals rows=1 posts (27968).
- Rows/payload: `combined_payload_bytes` mean 3,162,336 B/card-iter; `return_bytes` mean 3,088,896 B (same as R51, framed compression vs R50 3,118,029 B; same-card total 98,844,672 B/iter); total posted rows 80440 (unchanged from R51/R50); posts 54204 (R51 80440, R50 43674); clipped nonzero 0.
- Per-post cost BS512: `prepare_us` 5.660 (R51 4.032, R50 6.714), `issue_us` 1.202 (R51 1.181), `codec_stall_us` 0.306 (R51 0.430, R50 0.335); with 2-row batches the average posted rows per post rises from 1.0 to 1.484, so rows total stays 80440 while WQE count drops 32.6%.
- BS1/BS32: 160/5115 posts, all rows=1; prepare 5.358/2.975, issue 3.689/2.440, codec 0.053/0.205; payload totals 983,040 B / 31,439,360 B.

### Half-relay pair batches and paired return accounting (BS512)

- `relay_frame_rows` = **15116** each of the 5 iterations (whole-run 75580, mean 472.375/card-iter), unchanged vs R50/R51.
- `relay_pair_batches` (half-region two-row consecutive processing, separate from cross-host WRITE batching) per iter **4034 / 3967 / 4032 / 3970 / 4024** (whole-run total **20027**, mean 125.169/card-iter); active core rows 5096 (all `remote_reduce`), mean 3.930 pairs/core-active-iter; `relay_pair_waves` valid 8-bit masks with `popcount == relay_pair_batches` per row and sum 20027 per run; per-wave core-level instances W0 540, W1 2643, W2 1914, W3 2823, W4 3020, W5 2696, W6 3165, W7 3226.
- `roce_supply`: `relay_pairs_merged` per iter 3074/2991/2993/3001/3059 (total **15118**), `relay_pairs_split` per iter 960/976/1039/969/965 (total **4909**); merged+split == upstream `relay_pair_batches` on every iteration (3074+960=4034, 2991+976=3967, 2993+1039=4032, 3001+969=3970, 3059+965=4024).
- `roce_posts`: `rows in {1,2}` on all 54204 posts; cross-tab (rows, from_relay_pair): (1,0) 18150, (2,0) 11118, (1,1) 9818, (2,1) 15118. Per iteration `from_relay_pair=1 & rows=1 == 2 x split` (1920/1952/2078/1938/1930) and `from_relay_pair=1 & rows=2 == merged` (3074/2991/2993/3001/3059); total `from_relay_pair=1` 24936 == merged + 2 x split. Matching by (iteration, sender rank XOR 8, QP core, wave) against upstream masks: **54204/54204 matched, 0 mismatched** (266 posts had no upstream mask record; same modeling tolerance as prior rounds). BS1/BS32 posts 160/5115 all rows=1, no relay pairs.
- `relay_pair_batches` split ratio: 4909/20027 = **24.5%** pairs split into two single-row WRITEs, 75.5% merged into one two-row WRITE.

### W0-W7 post structure (BS512, whole run, 160 card-iterations)

| wave | total posts | single posts | pair posts | pair ratio | from_relay_pair=1 | first post mean µs | last post mean µs |
|:---|---:|---:|---:|---:|---:|---:|---:|
| W0 | 5906 | 1762 | 4144 | 0.702 | 647 | 88.469 | 181.286 |
| W1 | 8212 | 6359 | 1853 | 0.226 | 3987 | 91.774 | 196.182 |
| W2 | 7113 | 4171 | 2942 | 0.414 | 2424 | 126.266 | 197.814 |
| W3 | 6412 | 2784 | 3628 | 0.566 | 3238 | 147.720 | 210.710 |
| W4 | 6239 | 2393 | 3846 | 0.616 | 3358 | 169.540 | 222.149 |
| W5 | 6595 | 3180 | 3415 | 0.518 | 3122 | 190.703 | 242.360 |
| W6 | 6628 | 3196 | 3432 | 0.518 | 3853 | 209.464 | 246.549 |
| W7 | 7099 | 4123 | 2976 | 0.419 | 4307 | 222.804 | 254.837 |

- Prime QP first posts (qp 0-7, 1280 card-iter QPs) are all single-row, as required.

### Lookahead / prefetch / helper supply (BS512)

- Per card-iteration means (tail): `owner_prefetches` 515.475, `relay_prefetches` 472.069, `prefetch_ready` 608.837, `lookahead_windows` 244.150 (sum 39064), `lookahead_hits` 119.106 (sum 19057); both `hits <= windows` and `prefetch_ready <= owner + relay` hold on every card-iteration.
- Per-core (`remote_reduce` role, 5120 core-iterations): `owner_prefetches` 16.109, `relay_prefetches` 14.752, `prefetch_ready` 19.026, `lookahead_windows` 7.630, `lookahead_hits` 3.722, `relay_pair_batches` 3.912; roles: remote_reduce 5120 / compressor 2240 / scatter 1280 / index 320.
- `late_helper_rows` (single column = `member_helper_late_rows` + `remote_helper_late`): mean 3.038/card-iter, whole-run total **486** (member late 301, remote late 185), max 96; `member_helper_late_rows >= remote_helper_late` on every row. `member_helper_encoder_rows == member_helper_packed_rows` = 438,525 total (2740.781/card-iter, unchanged vs R49/R50/R51); `remote_helper_candidates == packed + late` = 1563.906/card-iter.
- `member_helper_cores` 14; `member_helper_window_core_us` 1298.369 (=92.741 µs per helper core); `member_helper_ns_per_row` 473.729 (R51 487.655, -13.926 ns/row); `member_helper_first_publish_us` 24.359 (R51 24.286); `last_member_helper_us` 119.117 (R51 122.093); `remote_last_submit_us` 141.336 (R51 143.667); `udma_wqes` 1620.144; `udma_bytes` mean 25,418,153 B; `first_relay_frame_us` 50.884 (R51 50.726), i.e. +35.229 µs after `combined_first_us` 15.655 (R51 +35.585).

### Tail recovery and remaining bottleneck (BS512)

- `combine_tail` R51 -> R52 (µs): `first_return_us` 58.785 -> **60.542 (+1.757)**, `last_return_us` 248.636 -> **237.191 (-11.445)**, `last_observed_us` 273.344 -> 266.237 (-7.107), `final_first_us` 119.715 -> 119.045 (-0.670), `final_last_us` 280.257 -> 273.279 (-6.978), `output_done_us` 281.191 -> 274.506 (-6.685), `end_us` 281.379 -> 274.699 (-6.680), `combined_first_us` 15.140 -> 15.655 (+0.515), `combined_last_us` 248.636 -> 237.191.
- Timeline monotonic on 160/160 card-iterations: first_publish 24.359 <= last_member_helper 119.117 <= remote_last_submit 141.336 <= last_return 237.191 <= last_observed 266.237 <= final_last 273.279 <= output_done 274.506 <= end 274.699 µs. Last-role counts: remote_reduce 65, compressor 60, scatter 35.
- Supply model R51 -> R52 (BS512 means, µs): `first_post_us` 58.394 -> 60.239 (+1.845), `last_post_us` 248.476 -> **237.055 (-11.421)**, `all_active_started_us` 118.970 -> 114.879 (-4.091), `rows25/50/75_post_us` 115.302/163.738/206.623 -> **113.526/160.798/201.701** (-1.776/-2.940/-4.922), `payload25/50/75` 115.302/163.738/206.623 -> 113.526/160.798/201.701, `max_card_post_gap_us` 5.107 -> 5.091, `model_service_us` 123.556 -> 123.556, `model_idle_us` 66.808 -> **54.390 (-12.418)**, `model_max_idle_us` 4.780 -> 4.419, `idle_overlap_next_prep_us` 9.532 -> 8.487, `idle_overlap_next_issue_us` 56.933 -> 45.767, `prep_core_us` 2026.974 -> 1917.487 (-109.487), `issue_core_us` 593.499 -> 407.272 (-186.227), `codec_stall_core_us` 216.299 -> 103.530 (-112.769).
- Interpretation: merging ready return pairs cuts WQE count from 16358 to ~11062-11178 per iteration (-32%), and cuts `issue_core_us`/`codec_stall_core_us` by ~31%/52% vs R51 while `last_return` moves 11.4 µs earlier and `model_idle_us` drops 12.4 µs. `prepare_us` rises back to 5.660 µs/post (R51 4.032) as the encoder keeps seven VF parameters in registers and prepares paired frames, and `first_return` slips +1.8 µs, but the late tail dominates. R52 clean 255.2666 is still +30.3676 µs above target and +14.8788 above R46.

## BS1/BS32 short paths

- BS1 short means (µs): polls 20.506, inputs 33.694, forwarded 0.438, prefetches 0, first_probe 6.658, owner_ready 21.462, half_ready 21.670; core paired probe->owner_ready 14.784, probe->half_ready 14.985, half->owner_ready 0.063 (160 pairs, 155 with half). BS1 gather_cores 2, borrowed_senders 8.
- BS32 short means: polls 276.462, inputs 536.719, forwarded 7.156, prefetches 86.019, first_probe 9.799, owner_ready 20.578, half_ready 26.188; core paired probe->owner_ready 21.086, probe->half_ready 21.604, half->owner_ready 0.084 (5115 pairs, 4775 with half).
- BS1/BS32 combine tail R51 -> R52 (µs): BS1 first_return 29.852 -> 30.799, last_return 29.861 -> 30.807, last_observed 42.498 -> 43.520, final_last 44.593 -> 45.845, output_done 44.726 -> 46.117, end 44.996 -> 46.406; BS32 first_return 30.927 -> 30.115, last_return 43.746 -> 43.159, last_observed 57.852 -> 57.281, final_last 58.684 -> 58.173, output_done 59.184 -> 58.678, end 59.450 -> 58.960. Short-path structure passes; BS1 combine regressed +1.410 µs, BS32 combine improved -0.490 µs vs R51.
- Witness counters (`witness_sent/received/escapes`) are 0 on all BS (R52 combines still do not emit witness rows); only schema presence and `sent == received == 0` are verifiable this round.

## Exit logs

- Both runners exit 0 (`logs/exits_node0.txt` = 0, `logs/exits_node1.txt` = 0); no Traceback / AssertionError in either run log; logs sanitized and gzipped in the archive. No attempt failures this round.

## Reproduction notes

- Rebuild both nodes from protocol commit `6a1d568919de4867faa0bbbc4c8324b6d1c9e1a1` (submodule init, `build_shmem.py --rebuild`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1) while holding `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window (non-detached `docker exec` blocks the node runner; do not release after launching). Never modify the lock file. Require 16/16 NPU idle on both hosts at GO and launch both nodes within <=10 s (this round 0 s).
- Regenerate tables with `tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r52_summary.csv` and run `analysis_r52.txt` / `checks_r52.txt` (177/177 expected) on the merged 32-rank run directory. R51/R50/R49 comparison uses archived merged data (`12300952__grs6mm9`, `12300923_0rvstfxr`, `12300849_sk9mz0mw`), R46/R47 reference values are from earlier reports.
