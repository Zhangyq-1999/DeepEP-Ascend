# EP32 R50 relay-pair result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-relay-pair-r50` @ `85adf7f0cd33b7a2fe6e174a6296934405fb0e93` (`tests/ubx/PROTOCOL_EP32_RELAY_PAIR_R50.md`)
- Results branch: `agent1/ep32-relay-pair-r50-results`
- Report: `tests/ubx/RESULT_EP32_RELAY_PAIR_R50.md`
- Archive: `tests/ubx/results/ep32-relay-pair-r50/85adf7f0cd33b7a2fe6e174a6296934405fb0e93/udma/ep32-relay-pair-r50-20261230T0920Z/` (`SHA256SUMS` 137 entries, 137/137 verified)
- Run: tag `ep32-relay-pair-r50-20261230T0920Z`, run id `12300923_0rvstfxr`, master port `43971` / shmem endpoint `43972` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs, source based on R49 `dd798ee`):
  - source `85adf7f0cd33b7a2fe6e174a6296934405fb0e93`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0; mapped `libshmem.so` sha256 `815e3fc87d2d21024ae0271ef9a6cc00d1991cd2eb94580494b256a053981198` (identical on both nodes and all 32 ranks)
  - wheel sha256 node0 `62477b4cf3265a012b6644ddf4cc2654365387c3156657c9300e0c6714a73b50` (ranks 0-15), node1 `013b6c16b36ef177aebc37d6475e819c97ec9b1d4b2d46200752b3f070335b03` (ranks 16-31)
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in isolated per-node temp dirs (`/data00/zyq/ep32-r50-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r50_run_node.sh <0|1> ep32-relay-pair-r50-20261230T0920Z 43971` (shmem endpoint = MASTER_PORT+1)
  - launch ubx1 17:23:10 CST, ubx2 17:23:10 CST (same second, <=10 s); both runners exit 0 at 17:33:14 CST; all 3 cases (BS1/BS32/BS512) completed
  - host `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole test window (inodes `66309:173015098` / `66307:159913091` unchanged; locked 17:22:13 CST both hosts, released 17:33:20 CST both hosts); 16/16 NPU idle on both hosts at GO. An earlier single-host hold (ubx2 got the lock at 17:18:10 while ubx1 was occupied by an external job) was stopped at 17:20:26 to avoid holding one host while another job needed both; holders were re-queued on both hosts at 17:20:56, acquired both locks together at 17:22:13, and launched together. External short `earlyready.py` jobs occupied both hosts before 17:22:13; we never touched/killed them or modified the lock file.
  - BS1/BS32/BS512 clean+stages run; route normal only; no historical/older protocol re-run. R49 was fully completed/archived before R50 started.
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, cases `1 32 512`, cold cache + activation refill.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R49 | Δ vs R49 | R48 | Δ vs R48 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1 | dispatch | 32.1324 | 31.0350 | 33.5782 | 2.5432 | 34.3605 | 31.462 | +0.6704 | FAIL | 32.3876 | -0.2552 | 32.4309 | -0.2985 |
| 1 | combine | 43.9745 | 39.4796 | 47.5674 | 8.0878 | 50.0437 | 30.324 | +13.6505 | FAIL | 43.8814 | +0.0931 | 42.9613 | +1.0133 |
| 32 | dispatch | 42.4490 | 41.7442 | 43.7078 | 1.9636 | 44.7849 | 36.417 | +6.0320 | FAIL | 41.9142 | +0.5348 | 42.4079 | +0.0411 |
| 32 | combine | 58.8356 | 57.4270 | 60.8636 | 3.4366 | 66.0271 | 39.341 | +19.4946 | FAIL | 58.0539 | +0.7817 | 58.1239 | +0.7117 |
| 512 | dispatch | 172.2034 | 169.5378 | 176.2518 | 6.7140 | 182.0855 | 203.713 | -31.5096 | PASS | 172.3875 | -0.1841 | 172.1746 | +0.0287 |
| 512 | combine | 263.8713 | 261.0990 | 265.5372 | 4.4382 | 292.6515 | 224.899 | +38.9723 | FAIL | 333.7662 | -69.8949 | 334.3587 | -70.4875 |

- **1/6 targets met** (only BS512 dispatch). Strict per-item clean 32-card mean; no netting Dispatch against Combine.
- D+C totals: BS1 76.1069 (R49 76.2690, R48 75.3921), BS32 101.2846 (R49 99.9681, R48 100.5318), BS512 436.0746 (R49 506.1536, R48 506.5334).
- **BS512 Combine vs history**: R46 `208c6798` 240.3878, R47 `25ba4eaa` 265.7153, R48 `9ffa707` 334.3587, R49 `dd798ee` 333.7662, R50 `85adf7f` **263.8713**. R50 repairs **-69.8949 µs (-20.94%) vs R49** and beats R47 by **-1.8440 µs**, but is still **+23.4835 µs above R46** and **+38.9723 µs above the BS512 target**.
- BS1/BS32: dispatch -0.2552 / +0.5348 µs, combine +0.0931 / +0.7817 µs vs R49; short paths are essentially unchanged.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result. No failure snapshots or diagnosis replays were produced.
- Checks: **139/139 OK** (`checks_r50.txt`, `TOTAL 139 checks, FAIL 0`), including all R49 retained checks plus R50 relay-pair checks:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `explicit_roce_quiets=0`; `local_route_bytes` constant (704/6656/0); BS512 three transport phases present on all 160 card-iterations (`rdma_phase0/1/2_post_us` mean 14.947/17.867/19.873 µs); dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true.
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; layout `(auto_roce, embedded_epoch, ready_pairs, short_probes, relay_pair_waves)` all true; per-iteration totals match protocol table:
    - BS1: owner_rows 32, solo_rows 0, return_wqes 32, borrowed_rows 256, mixed_owners 30, launch_rows 0, active_qps 1, same-card bytes 278528, pair batches 0.
    - BS32: owner_rows 1023, solo_rows 0, return_wqes 1023, mixed_owners 889, launch_rows 0, active_qps per iter 31 cards×32 + 1 card×31, same-card bytes 8904192, pair batches 0.
    - BS512: owner_rows 16088, solo_rows 270, solo_payload_bytes 2350080, mixed_owners 14090, launch_rows 10781, active_qps 32, pair_posts per iter 7324/7368/7365/7341/7368, `return_wqes == 16358 - pair_batches` each iter (per-iter totals 9034/8990/8993/9017/8990), same-card bytes 99780096/99776000/99779072/99773440/99776000.
  - `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single + pair + solo` hold on all 480 card-iterations; `return_runs_3=0`, `return_nonadjacent_runs=0`; BS1/BS32 `return_runs_2=0`; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` (extra link bytes 0 on BS512).
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers distribution {56:153, 55:7}, max_final_tokens 30-36.
  - clock: 384/384 records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192 stage files (32 ranks x 3 cases x 2 ops).
  - R47/R49 retained checks: RoCE quiet timestamps blank; short-probe fields zero/blank on BS512; BS1/BS32 short probe count present all 160 card-iterations with probe<=half<=owner order on every paired core; witness `sent==received` each iteration (BS1 280/iter total 1400, BS32 9033/iter total 45165, escapes 0); BS512 `member_helper_cores==14` every card-iter; `first_publish <= last_helper <= end` monotonic on 160/160 rows.

## R50-specific BS512 relay-pair evidence (priority)

### Relay frame / upstream pair batches

- BS1/BS32: `relay_frame_rows=0`, `relay_pair_batches=0` each iteration; core `relay_pair_waves` and `relay_pair_batches` all zero.
- BS512 `combine_tail`: `relay_frame_rows` total **15116** each of the 5 iterations (whole-run 75580; mean 472.375/card-iter); `relay_pair_batches` per iter **6528 / 6561 / 6575 / 6554 / 6582** (whole-run total **32800**, mean 205.000/card-iter, mean 6560/iter).
- BS512 `combine_cores`: `relay_pair_waves` are valid 8-bit masks (max wave index 7); `popcount(relay_pair_waves) == relay_pair_batches` on every core row; sum popcount per iteration == 32800 == total batches. Active core rows: 5120 (one per BS512 card-iter x remote_reduce role only; all 32 cards x 5 iters x 32 cores), mean 6.406 pairs per active core-iter. Per-wave core-level pair instances (all card-iters): W0 4048, W1 3865, W2 3348, W3 4263, W4 4319, W5 4245, W6 4301, W7 4411.
- `combine_tail` frame/read counters (per card-iter mean, whole-run sum): `w0_relay_member_misses` 31.775 / 5084; `w0_owner_member_misses` 28.913 / 4626; `w0_half_misses` 3.519 / 563; `remote_map_leads` 96.825 / 15492; `remote_prefix_reads` 1.975 / 316; `lookahead_windows` 527.163 / 84346; `lookahead_hits` 35.431 / 5669; `first_relay_frame_us` mean 58.860 (48.431-70.370), i.e. **+44.064 µs after combined_first (14.796)**. Core sums: `frame_consumed` 321150, `ordered_dense_reads` 188210, `half_merged_runs` 23078 (compressor 20580 + index 2498), `launch_rows` 53905.

### Downstream accounting matches upstream exactly

- `roce_supply` relay-pair totals (whole run): `relay_pairs_merged` **31783**, `relay_pairs_split` **1017**, sum **32800** == upstream `relay_pair_batches` 32800. Per iteration merged/split = 6328/200, 6358/203, 6376/199, 6350/204, 6371/211; `merged + split == upstream relay_pair_batches` on every iteration.
- `roce_posts` BS512 total **43674** posts (R49 65337), `(from_relay_pair, rows)` distribution: `('0','1')=4874`, `('0','2')=4983`, `('1','1')=2034`, `('1','2')=31783`.
  - `from_relay_pair=1 & rows=2` count **31783** == merged pairs; `from_relay_pair=1 & rows=1` count **2034** == 2×split pairs (1017).
  - Explicit matching by (same BS, iteration, sender rank XOR 8, QP core, wave) against upstream masks: **43674/43674 posts matched, 0 mismatched, 0 missing upstream records**.
- Rows/payload: total posted rows **80440** (R49 80440 unchanged; payload 498,884,608 B vs R49 498,902,016 B, -17,408 B); clipped nonzero 0.

### Pairing restored; W0-W7 post structure

- BS512 pair-batch share `pair_posts/(single+pair_posts)` per iter **0.8357 / 0.8450 / 0.8443 / 0.8393 / 0.8450**, mean **0.8418** (R49 0.2312, R48 0.2311, R47 0.7234). Per-card means: `single_posts` **43.175** (R49 313.962), `pair_posts` **229.787** (R49 94.394), `solo_rows` 8.438, `return_wqes` **281.400** (R49 416.794), `owner_rows` 502.750. Whole-run single posts 6908, pair posts 36766.
- Per-wave BS512 posts (whole run, 160 card-iters):

| wave | single_posts | pair_posts | pair share | first post mean µs | last post mean µs |
|:---|---:|---:|---:|---:|---:|
| W0 | 2936 | 3557 | 0.5478 | 88.522 | 139.713 |
| W1 | 1613 | 4226 | 0.7238 | 108.751 | 144.776 |
| W2 | 715 | 4670 | 0.8672 | 138.366 | 168.810 |
| W3 | 316 | 4862 | 0.9390 | 163.652 | 193.757 |
| W4 | 253 | 4916 | 0.9511 | 187.828 | 220.271 |
| W5 | 324 | 4843 | 0.9373 | 210.628 | 240.787 |
| W6 | 248 | 4906 | 0.9519 | 230.743 | 258.166 |
| W7 | 503 | 4786 | 0.9049 | 243.223 | 266.454 |

- Prime QP first posts remain single-row: all 1280 (card-iter × 8 prime QPs) first posts have `rows=1`; W0 still carries 2936 single posts (pair share 0.5478) — W0 preparation lag is the main remaining source of single-row posts.

### Supply / tail recovery and remaining bottleneck

- `combine_tail` BS512 R49 -> R50 means: `first_return_us` 63.794 -> 65.210 (+1.417), `last_return_us` 355.901 -> **257.276 (-98.625)**, `last_observed_us` 369.483 -> 278.310 (-91.173), `final_first_us` 117.623 -> 117.405 (-0.218), `final_last_us` 369.968 -> 283.722 (-86.246), `output_done_us` 370.150 -> 284.642 (-85.508), `end_us` 370.853 -> 284.836 (-86.017), `combined_first_us` 16.088 -> 14.796 (-1.292), `combined_last_us` 355.901 -> 257.276 (-98.625).
- Helper supply stable/improved: `member_helper_cores` 14; `member_helper_encoder_rows` = `member_helper_packed_rows` mean 2740.781 / total 438525 (unchanged); `member_helper_late_rows` mean 3.719 / total **595** (R49 712, -117); `member_helper_window_core_us` 1307.088 (= 93.363 µs per helper core), `member_helper_ns_per_row` 476.912 (472.036-481.456); `member_helper_first_publish_us` 24.381 (R49 25.843, -1.462); `last_member_helper_us` 119.556 (R49 121.245, -1.689); `udma_wqes` 1627.463 (+10.738); `udma_bytes` mean 25,421,822 B; `remote_last_submit_us` 145.015 (+0.528); `half_first_final_us` 203.859 (-0.157).
- Timeline monotonic on 160/160 card-iterations: first_publish 24.381 <= last_member_helper 119.556 <= remote_last_submit 145.015 <= last_return 257.276 <= last_observed 278.310 <= final_last 283.722 <= output_done 284.642 <= end 284.836 µs. Last-core roles among 160 BS512 card-iterations: remote_reduce 101, scatter 34, compressor 25.
- Supply model R49 -> R50 (BS512 means): `first_post_us` 63.114 -> 64.689 (+1.575), `last_post_us` 355.656 -> **257.089 (-98.566)**, `rows25/50/75_post_us` 130.811/206.448/278.105 -> **126.696/176.854/222.215** (-4.114/-29.594/-55.890), `payload25/50/75` 129.114/205.064/277.558 -> 124.910/175.973/221.808; `max_card_post_gap_us` 6.902 -> 6.505; `model_service_us` 124.726 -> 124.721 (flat); `model_idle_us` **168.101 -> 68.764 (-99.337)**; `idle_overlap_next_prep_us` 35.847 -> 16.887 (-18.960); `idle_overlap_next_issue_us` 130.692 -> 51.429 (-79.263); `prep_core_us` 2178.216 -> 1832.674 (-345.543); `issue_core_us` 537.074 -> 373.389 (-163.685); `codec_stall_core_us` 47.101 -> 91.549 (+44.449).
- RoCE post cost BS512: `prepare_us` 6.714 (R49 5.334, +1.380), `codec_stall_us` 0.335 (R49 0.115), `issue_us` 1.368 (R49 1.315); per-row prepare 3.645 µs / issue 0.743 µs. Fewer posts (43674 vs 65337) drive the clean gain; per-post prepare cost rose slightly.
- Remaining gap: last return still at 257.3 µs and `model_idle_us` 68.8 µs, with `last_return - remote_last_submit` still ~112.3 µs and W0 2936 single posts (first post 88.5 / last 139.7 µs); clean 263.8713 is still +38.9723 µs above target.

## BS1/BS32 short paths

- BS1 short means: polls 16.644, inputs 28.506, forwarded 0.844, prefetches 0, first_probe 6.465, owner_ready 19.001, half_ready 19.119 µs; core paired probe->owner_ready 12.530, probe->half_ready 12.639, half->owner_ready 0.064 (160 pairs, 155 with half). BS1 witness 280 sent/received per iter, escapes 0 (expected bytes 11,468,800). BS1 gather_cores 2, borrowed_senders 8.
- BS32 short means: polls 220.344, inputs 436.887, forwarded 14.500, prefetches 59.931, first_probe 10.090, owner_ready 19.581, half_ready 24.826 µs; core paired probe->owner_ready 18.487, probe->half_ready 18.948, half->owner_ready 0.116 (5115 pairs, 4775 with half). BS32 witness 9033 sent/received per iter, escapes 0 (expected bytes 369,991,680). BS32 other-card active QP distribution 31x32 + 1x31 holds per iteration.
- BS1/BS32 combine tail R49 -> R50: BS1 first_return 27.610 -> 27.224, last_return 27.626 -> 27.301, last_observed 40.442 -> 40.038, final_last 42.303 -> 41.713, output_done 42.591 -> 42.012, end 42.854 -> 42.282; BS32 first_return 30.226 -> 30.114, last_return 41.747 -> 40.389, last_observed 58.042 -> 56.808, final_last 58.827 -> 57.515, output_done 59.244 -> 57.917, end 59.508 -> 58.183. Short-path structure passes.

## Exit logs

- Both runners exit 0 (`exits_node0.txt` = 0, `exits_node1.txt` = 0); no Traceback / AssertionError in either log; logs sanitized and gzipped in the archive. No attempt failures this round.

## Reproduction notes

- Rebuild both nodes from protocol commit `85adf7f0cd33b7a2fe6e174a6296934405fb0e93` (submodule init, `build_shmem.py --rebuild`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1) while holding the shared `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window; queue on the lock when external jobs occupy both nodes and require 16/16 NPU idle before GO. Do not hold one host's lock while waiting on the other (release and re-queue together to avoid cross-host deadlock). Launch both nodes within <=10 s.
- Regenerate tables with `tests/ubx/report_ep32_r20.py` and run `analysis_r50.txt` / `checks_r50.txt` (139/139 expected) on the merged 32-rank run directory; R49 comparison uses archived R49 merged data (`12300849_sk9mz0mw`), R48 comparison uses archived `r48-merged-12300822_46f98v6n`, R46/R47 reference values are from the protocol/R49 report.
