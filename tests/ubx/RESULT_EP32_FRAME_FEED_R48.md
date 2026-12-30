# EP32 R48 frame-feed result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-frame-feed-r48` @ `9ffa70715a16c8c5555ccc8a460b821387f5ba98` (`tests/ubx/PROTOCOL_EP32_FRAME_FEED_R48.md`)
- Results branch: `agent1/ep32-frame-feed-r48-results`
- Report: `tests/ubx/RESULT_EP32_FRAME_FEED_R48.md`
- Archive: `tests/ubx/results/ep32-frame-feed-r48/9ffa70715a16c8c5555ccc8a460b821387f5ba98/udma/ep32-frame-feed-r48-20261230T0819Z/` (`SHA256SUMS` 136 entries, all verified)
- Run: tag `ep32-frame-feed-r48-20261230T0819Z`, run id `12300822_46f98v6n`, master port `42771` / shmem endpoint `42772` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs):
  - source `9ffa70715a16c8c5555ccc8a460b821387f5ba98`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`; patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0; actual mapped `libshmem.so` sha256 `2bef929d6cce730b43c523e926340bd5976724e389738a454cb83f860163c7ac` (identical on both nodes, single hash across 32 ranks)
  - wheel sha256 node0 `442596aac8a7805838deb6fa51392920525efb6a63a93371f742bcb6cb898371` (ranks 0-15), node1 `b7551cea6b77733c17fdd84e7cf0b35716b06d0670869b12a961892fe5dc0720` (ranks 16-31)
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in per-node isolated temp dirs (`/data00/zyq/ep32-r48-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r48_run_node.sh <0|1> ep32-frame-feed-r48-20261230T0819Z 42771` (shmem endpoint = MASTER_PORT+1)
  - launch ubx1 16:22:22 CST, ubx2 16:22:23 CST (1 s gap); both runners exit 0; all 3 cases (BS1/BS32/BS512) completed
  - host `/data01/tiger/ep32.device.lock` exclusive flock held on both nodes for the whole test window (inodes `66309:173015098` / `66307:159913091` unchanged; locked 16:22:07 both CST, released 16:32:07/09 CST); 16/16 NPU idle on both hosts at launch. An external `earlyready.py` job occupied both hosts and the device lock from before 16:20 until 16:22; our holders queued on flock (START 16:20:06/08) without touching it and launched immediately after release.
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, cases `1 32 512`, route `normal` only, clean + stages.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | stages | target (<) | margin | verdict | R47 | Δ vs R47 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.4309 | 31.4386 | 33.6310 | 34.3219 | 31.462 | +0.9689 | FAIL | 32.5798 | -0.1489 |
| 1 | combine | 42.9613 | 37.5002 | 46.2120 | 50.7077 | 30.324 | +12.6373 | FAIL | 44.2291 | -1.2678 |
| 32 | dispatch | 42.4079 | 41.3468 | 43.5248 | 45.1332 | 36.417 | +5.9909 | FAIL | 42.1315 | +0.2765 |
| 32 | combine | 58.1239 | 56.3408 | 61.0148 | 67.0498 | 39.341 | +18.7829 | FAIL | 57.8768 | +0.2471 |
| 512 | dispatch | 172.1746 | 168.3778 | 174.4076 | 182.1263 | 203.713 | -31.5384 | PASS | 172.0152 | +0.1595 |
| 512 | combine | 334.3587 | 326.2792 | 341.0256 | 375.3297 | 224.899 | +109.4597 | FAIL | 265.7153 | +68.6435 |

- 1/6 targets met (only BS512 dispatch). BS1/BS32 nearly unchanged vs R47 (BS1 combine -1.27 µs, BS32 combine +0.25 µs); **BS512 combine regressed +68.64 µs** to 334.3587 µs.
- D+C totals: BS1 75.3921 (R47 76.8089), BS32 100.5318 (R47 100.0082), BS512 506.5334 (R47 437.7304).
- Slowest-fastest card spread: dispatch 2.1924 / 2.1780 / 6.0298 µs, combine 8.7118 / 4.6740 / 14.7464 µs for BS1 / BS32 / BS512.
- R47 far-end comparison (two measured SHAs): R47 `25ba4eaa` was 265.7153 µs vs R46 `ee8686d2` 240.3878 µs (+25.3275 µs, matching the remote +25 µs report). R48 `9ffa70715` is 334.3587 µs: +68.6435 µs vs R47 `25ba4eaa`, and +93.9709 µs vs R46 `ee8686d2`. Operator: combine, BS512 clean mean, 32-rank kernel_us last-5 mean.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result.
- Checks: **122/122 OK** (`checks_r48.txt`), `TOTAL 122 checks, FAIL 0`:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `local_route_bytes` 704/6656/0; `explicit_roce_quiets=0`; dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true (96/96 stage files).
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; combine layout `(auto_roce, embedded_epoch, ready_pairs, short_probes)` all true (96/96); per-iteration totals match protocol expectations (BS1 owner 32, solo 0, mixed 30, return_wqes 32; BS32 owner 1023, solo 0, mixed 889, return_wqes 1023; BS512 owner 16088, solo 270, mixed 14090, solo_payload 2350080, launch 10781); `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single + pair + solo` hold on all 480 card-iterations; BS1/BS32 `pair_posts=0`; `return_runs_3=0` and `return_nonadjacent_runs=0` everywhere; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` for all three sizes.
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers 36-48, max_final_tokens 30-40.
  - clock: 384/384 records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192 stage files (32 ranks x 3 cases x 2 ops).
  - `half_tokens_before_quiet`: nonnegative everywhere; all RoCE combine quiet timestamps blank.

## R48-specific evidence

### Short-line witness frames (BS1/BS32, long path BS512 zero/blank)

- Per-iteration 32-card totals are exact and constant across all 5 measured iterations; `witness_sent == witness_received` every iteration, `witness_escapes = 0`:
  - BS1: 280 sent / 280 received per iteration (total 1400 over 5 iters), wire bytes = `8192*280 + 32*0` = 2,293,760 B/iter; per card-iteration mean sent 8.75.
  - BS32: 9033 sent / 9033 received per iteration (total 45165 over 5 iters), wire bytes = `8192*9033` = 73,998,336 B/iter; per card-iteration mean sent 282.28.
  - BS512: witness fields all 0 (`witness_sent=witness_received=witness_escapes=0`), long path uses frame feed instead (below).
- BS1/BS32 other new counters (`relay_frame_rows`, `remote_map_leads`, `remote_prefix_reads`, `lookahead_*`, `w0_*_misses`, `first_relay_frame_us`) are all zero/blank on 160/160 card-iterations; BS1 short probes and BS32 short probe/prefetch behavior retained:
  - short means BS1: polls 14.044, inputs 23.613, forwarded 0.844, prefetches 0, first_probe 7.271, owner_ready 19.326, half_ready 19.454 µs (R47 14.106/23.694/0.844/0/6.964/19.496/19.621).
  - short means BS32: polls 229.581, inputs 451.244, forwarded 14.500, prefetches 65.362, first_probe 10.438, owner_ready 19.357, half_ready 25.376 µs (R47 246.331/466.256/14.500/63.681/10.224/19.021/24.495); BS32 `short_prefetches` core total 10458 (>0, remote_reduce only), BS1 total 0.
- BS1 four-segment timing (µs, 160 pairs): first probe 7.280, owner_ready 19.326, probe->owner 12.046, owner->prepare_start 0.022, prepare 4.022, PUT->submit 3.635, first_post 27.005.

### BS512 frame-feed counters and new instrumentation

- `relay_frame_rows`: total 75580 over 5 iterations = 15116 per iteration, card-iter mean 472.375 (min 461, max 485).
- `remote_map_leads` total 11690 (card-iter mean 73.062, min 61, max 82); `remote_prefix_reads` total 133 (mean 0.831, max 15); `lookahead_windows` total 137293 (mean 858.081, min 831, max 879); `lookahead_hits` total 13463 (mean 84.144, min 63, max 108, hit rate ~9.8%).
- Wave-0 miss counters total/per card-iter: `w0_relay_member_misses` 5075 / 31.719 (29-32), `w0_owner_member_misses` 4634 / 28.962 (25-31), `w0_half_misses` 635 / 3.969 (1-13).
- `first_relay_frame_us` nonblank 160/160, mean 56.937 µs (median 56.523, min 46.743, max 65.916, p95 63.830); first_relay_frame - combined_first mean +41.564 µs. Per-card alignment: first relay frame 56.937 -> first owner `first_wqe`/first submit 62.601 (min 55.238, max 79.670, delta +5.664 µs) -> first roce post 62.628 (delta post-wqe +0.027 µs). R47 per-card first submit/first post was 60.489/60.514 µs, so the initial submission is only +2.11 µs later; the gap grows later in the iteration (supply below).
- Frame/read path changes vs R47 (whole-run core sums): `frame_consumed` 71430 -> 255366 (+183936); `ordered_dense_reads` 309050 -> 140533 (-168517); `window_probes` 149718 -> 177766 (+28048); `window_ready_slots` 718258 -> 695688 (-22570); `prefix_consumed` 901 -> 1020 (+119); `stage_fence_ticks_us` 121505.6 -> 2493.6 (-119012.0); `dense_map_bytes` 7516160 -> 7756032; `dense_payload_bytes` 2337669120 -> 2432403456. Packing: `packed_members` 380480 -> 395899 (+15419), `raw_members` 192325 -> 176906 (-15419), `late_helper_rows` 129475 -> 114056 (-15419), `packed_returns` 78593 -> 78576 (-17), `raw_returns` 1847 -> 1864 (+17). `cross_host_rdma_bytes - return_payload_bytes - solo_payload_bytes = 0` on all three sizes (BS512 510654464 / 498904064 / 11750400).
- Half-region subtotal / writeback wait: `half_payload_bytes` 994103296 -> 1000941056 (+6837760), `half_multimember_bytes` 686684160 -> 690240000 (+3555840), `half_first_final_us` 212.347 -> 217.720 (+5.373); `scatter_last_quiet_us` 318.209, `half_last_quiet_us` 296.444, `scatter_quiet_max_us` 20.584; `max_post_gap_us` 42.280; `codec_stall_core_us` 59.892 -> 33.079 (-26.813).

### BS512 supply, pairing collapse and per-post cost (main regression evidence)

- **Pairing collapsed**: pair-batch share `pair_posts/(single+pair_posts)` fell from R47 0.7234 to **0.2311** (per iter 0.2302/0.2313/0.2316/0.2300/0.2327); per-card share mean 0.231, median 0.230, min 0.189, max 0.293.
  - `return_wqes`/card-iter 300.156 -> **416.800** (+116.644); `single_posts` 80.688 -> **313.975** (+233.288); `pair_posts` 211.031 -> **94.388** (-116.644); solo unchanged 8.438; `owner_rows` unchanged 502.750.
  - Whole-run totals: single posts 12910 -> 50236 (+37326); pair posts 33765 -> 15102 (-18663); total roce posts 46675 -> **65338 (+18663)**. The post increase equals the pair loss exactly, and core `return_runs_2` drops 33765 -> 15102 (-18663); `return_runs_3=0` and `return_nonadjacent_runs=0` everywhere.
  - Code inspection: the pairing condition at the return-owner path (`const bool pair = (issued_ || ...) && DirectTeam() && activeBs_ >= 256U && ... && (L::CanPair(j, completeRows_) || Ready(2U, j + 1U))`) is unchanged between R47 and R48; the collapse is therefore coupled to the new frame-feed/consumption timing (fewer adjacent ready rows when the first row is emitted) rather than a changed expression.
- **Supply milestones delayed after start** (BS512 mean µs, R47 -> R48): first_post 60.514 -> 62.628 (+2.114); rows25 107.844 -> 128.383 (+20.539); rows50 156.095 -> 203.317 (+47.222); rows75 199.012 -> 274.694 (+75.681); last_post 227.952 -> **352.122 (+124.169)**; payload25/50/75 106.296/155.304/198.717 -> 126.418/202.156/274.141 (+20.1/+46.9/+75.4); max_card_post_gap 6.217 -> 6.895; `model_service` 124.720 -> 124.726 (+0.006, flat), `model_idle` 47.300 -> **165.051 (+117.751)**, `model_max_idle` 5.040 -> 6.421, `idle_overlap_next_prep` 9.555 -> 31.747 (+22.192), `idle_overlap_next_issue` 37.213 -> 131.950 (+94.737), `prep_core_us` 1555.380 -> 2207.830 (+652.450), `issue_core_us` 388.074 -> 561.219 (+173.145); normalized prepare/issue per row rose 4.392 / 1.116 µs (R47 prepare+issue total per row 3.866 equivalent basis; posts `prepare_us` 5.332 -> 5.407, `issue_us` 1.330 -> 1.374, `codec_stall_us` 0.205 -> 0.081). Service time is essentially flat; the extra 18,663 single-row posts stretch the per-card post stream and idle gaps (idle overlap next prep/issue +22.2/+94.7 µs), so `last_post`/`combined_last` moves +124.2 µs and clean combine +68.64 µs.
- BS1/BS32 post cost: BS1 160 posts, prepare/issue 4.022/3.635 µs (R47 4.381/3.437); BS32 5115 posts, 2.558/2.711 µs (R47 2.878/2.468); rows and payload totals unchanged (BS1 160 rows / 1392640 B, BS32 5115 / 44520960 B; BS512 rows 80440 with `{1:50236, 2:15102}` and wave0 `{1:3832, 2:3109}`, payload total 498904064 B (+24576 B vs R47)).

### RoCE records & tail timeline

- `roce_posts` rows: BS1 160, BS32 5115, BS512 65338 (R47 46675); clipped nonzero 0 on all sizes.
- Combine tail milestones (mean over 160 card-iterations, µs, BS1/32/512): combined_first 27.587 / 30.301 / 15.373; combined_last 27.601 / 41.297 / 352.368; first_return 27.587 / 30.301 / 63.385; last_return 27.601 / 41.297 / 352.368; last_observed 40.366 / 57.665 / 365.925; final_first 42.191 / 46.066 / 116.305; final_last 42.206 / 58.425 / 366.428; output_done 42.515 / 58.842 / 366.705; end 42.797 / 59.116 / 367.374; `end_after_output` 0.281 / 0.274 / 0.668.
- RoCE Quiet: combine tail `last_core_quiet_us/last_quiet_us/solo_quiet_end_us/last_core_quiet_begin_us` blank for all card-iterations; `explicit_roce_quiets=0` everywhere. URMA tails remain active only on BS512 (`scatter_last_quiet_us` 318.209, `half_last_quiet_us` 296.444); BS1/BS32 zeros.

## Exit logs

- Both runners exit 0 (`exits_node0.txt` = 0, `exits_node1.txt` = 0); no Traceback / AssertionError in either log; logs sanitized and gzipped in the archive. No attempt failures this round.

## Reproduction notes

- Rebuild both nodes from protocol commit `9ffa70715a16c8c5555ccc8a460b821387f5ba98` (submodule init, `build_shmem.py --rebuild`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1) while holding the shared `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window; queue on the lock when external jobs occupy both nodes and require 16/16 NPU idle before GO. Launch both nodes within <=10 s.
- Regenerate tables with `tests/ubx/report_ep32_r20.py` and run `analysis_r48.txt` / `checks_r48.txt` checks (122/122 expected) on the merged 32-rank run directory; R47 comparison uses the archived `r47-merged-12300755_q6xais1l` (`25ba4eaa`).
