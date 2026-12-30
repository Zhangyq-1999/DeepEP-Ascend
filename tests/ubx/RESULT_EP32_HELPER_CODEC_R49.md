# EP32 R49 helper-codec result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-helper-codec-r49` @ `dd798ee3ddb938a017077233d37d9b3fabf53d1b` (`tests/ubx/PROTOCOL_EP32_HELPER_CODEC_R49.md`)
- Results branch: `agent1/ep32-helper-codec-r49-results`
- Report: `tests/ubx/RESULT_EP32_HELPER_CODEC_R49.md`
- Archive: `tests/ubx/results/ep32-helper-codec-r49/dd798ee3ddb938a017077233d37d9b3fabf53d1b/udma/ep32-helper-codec-r49-20261230T0845Z/` (`SHA256SUMS` 137 entries)
- Run: tag `ep32-helper-codec-r49-20261230T0845Z`, run id `12300849_sk9mz0mw`, master port `43371` / shmem endpoint `43372` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs, source based on R48 `9ffa707`):
  - source `dd798ee3ddb938a017077233d37d9b3fabf53d1b`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0; mapped `libshmem.so` sha256 `35286204d758a13ac051b22a7a577228e1008d8f503d273aedefaf895d9725b6` (identical on both nodes and all 32 ranks)
  - wheel sha256 node0 `90f31a6adc01bebea07ee18bef8f19ff50dce8af841ce57f8ebb33a75c1a23b9` (ranks 0-15), node1 `85de7050f5bbff429c220c91619a3f0930ba80679c15f2f066aeb2bf59f9229b` (ranks 16-31)
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in isolated per-node temp dirs (`/data00/zyq/ep32-r49-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r49_run_node.sh <0|1> ep32-helper-codec-r49-20261230T0845Z 43371` (shmem endpoint = MASTER_PORT+1)
  - launch ubx1 16:49:09 CST, ubx2 16:49:11 CST (2 s gap); both runners exit 0; all 3 cases (BS1/BS32/BS512) completed
  - host `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole test window (inodes `66309:173015098` / `66307:159913091` unchanged; locked 16:48:44/43 CST, released 16:59:16/17 CST); 16/16 NPU idle on both hosts at GO. External `earlyready.py` dual-node job occupied both hosts and the device lock from before 16:48:44; our holders queued on flock (START 16:48:36/38) without touching the lock and launched immediately after release.
  - R48 was fully completed/archived before R49 started; no historical version was re-run for R49.
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, cases `1 32 512`, route `normal` only, cold cache + activation refill, clean + stages.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R48 | Δ vs R48 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.3876 | 31.0708 | 33.5714 | 2.5006 | 34.8428 | 31.462 | +0.9256 | FAIL | 32.4309 | -0.0433 |
| 1 | combine | 43.8814 | 39.0358 | 47.4856 | 8.4498 | 50.7053 | 30.324 | +13.5574 | FAIL | 42.9613 | +0.9201 |
| 32 | dispatch | 41.9142 | 40.7066 | 43.2236 | 2.5170 | 44.8511 | 36.417 | +5.4972 | FAIL | 42.4079 | -0.4937 |
| 32 | combine | 58.0539 | 56.2332 | 59.6278 | 3.3946 | 67.4248 | 39.341 | +18.7129 | FAIL | 58.1238 | -0.0700 |
| 512 | dispatch | 172.3875 | 169.5670 | 174.9570 | 5.3900 | 182.4420 | 203.713 | -31.3255 | PASS | 172.1746 | +0.2128 |
| 512 | combine | 333.7662 | 326.1744 | 341.7726 | 15.5982 | 378.7976 | 224.899 | +108.8672 | FAIL | 334.3587 | -0.5926 |

- **1/6 targets met** (only BS512 dispatch). Six required clean targets are not all met; target check uses the strict per-item clean 32-card mean and does not net Dispatch against Combine.
- D+C totals: BS1 76.2690 (R48 75.3921), BS32 99.9681 (R48 100.5318), BS512 506.1536 (R48 506.5334).
- **BS512 Combine vs R46/R47**: R46 `208c6798` 240.3878, R47 `25ba4eaa` 265.7153, R48 `9ffa707` 334.3587, R49 `dd798ee` **333.7662**. R49 only removes 0.5926 µs vs R48 and remains **+93.3784 µs above R46** (R47 was +25.3275 µs; R48 +93.9709 µs). BS512 target margin remains +108.8672 µs.
- BS1/BS32 combine: R49 43.8814 / 58.0539 vs R48 42.9613 / 58.1238 (BS1 +0.9201, BS32 -0.0700); short-path performance is essentially unchanged.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result. No failure snapshots or diagnosis replays were produced.
- Checks: **124/124 OK** (`checks_r49.txt`, `TOTAL 124 checks, FAIL 0`), including all R48 structural checks plus R49 helper fields:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `explicit_roce_quiets=0`; dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true.
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; layout `(auto_roce, embedded_epoch, ready_pairs, short_probes)` all true; per-iteration totals match protocol table (BS1 owner 32, solo 0, mixed 30, return_wqes 32; BS32 owner 1023, solo 0, mixed 889, return_wqes 1023; BS512 owner 16088, solo 270, mixed 14090, solo_payload 2350080, launch 10781); `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single + pair + solo` hold on all 480 card-iterations; BS1/BS32 `pair_posts=0`; BS512 total `return_wqes == 16358 - pair_batches` each iteration; `return_runs_3=0`, `return_nonadjacent_runs=0`; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` for all sizes.
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers distribution accepted (final work count unchanged from R48, no structure failure).
  - clock: 384/384 records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192 stage files (32 ranks x 3 cases x 2 ops).
  - R48 retained checks: witness sent==received each iteration, short-path probe ordering, RoCE quiet timestamps blank, URMA tail counters nonnegative; R49 added `member_helper_cores==14` on all 160 BS512 card-iterations and `first_publish <= last_helper <= end`.

## R49-specific BS512 helper-codec evidence

### Helper supply recovered strongly

Parsed from R49 `combine_tail.csv` (all means are per card-iteration unless noted, 160 BS512 rows):

- `member_helper_cores`: **14** every card-iteration; `member_helper_encoder_rows` mean **2740.781** (min 2687, max 2812), whole-run total **438525**.
- `member_helper_window_core_us`: mean **1318.242** core·µs (min 1286.618, max 1353.126); divided by 14 helper cores = **94.160 µs** average per-core window; divided by encoded rows = **480.985 ns/row** (`member_helper_ns_per_row` mean 480.985, min 474.733, max 486.068), i.e. window/rows and the reported ns/row agree exactly.
- `member_helper_first_publish_us`: mean **25.843** µs (min 23.372, max 28.496).
- `last_member_helper_us`: mean **121.245** µs (min 116.736, max 126.887), **-61.483 µs vs R48 182.728 µs**.
- `member_helper_late_rows`: mean **4.450** (whole-run total **712**) vs R48 total **114056** (-113344, almost all late rows eliminated). `member_helper_packed_rows` total **438525** (unchanged; all helper rows are encoded/packed).
- `remote_last_submit_us`: mean **144.486** µs (min 136.149, max 163.376), **-23.391 µs vs R48 167.877 µs**.
- `udma_wqes`: mean **1616.725** (min 1573, max 1658); `udma_bytes`: mean **25423311.8** B (min 25118944, max 25704768).
- Same-card same-iteration timeline is monotonic on 160/160 rows (0 violations): first_publish 25.843 <= last_member_helper 121.245 <= remote_last_submit 144.486 <= last_return 355.901 <= last_observed 369.483 <= final_last 369.968 <= output_done 370.150 <= end 370.853 µs.
- Half-region tail improved modestly: `half_first_final_us` **204.016** (R48 217.720, -13.704), `half_last_quiet_us` **250.897**, `scatter_last_quiet_us` **276.958**, `scatter_quiet_max_us` **17.970**; `max_post_gap_us` 43.896 (R48 42.280).

### Supply is fixed but overall Combine clean does not recover

- **Helper supply is no longer the tail**: all helper encoding finishes at 121.245 µs and the last cross-host submit is observed at 144.486 µs, yet BS512 last_return is still **355.901 µs**, last_observed **369.483 µs**, output_done **370.150 µs**, end **370.853 µs**. The remaining ~211.4 µs between `remote_last_submit_us` and `last_return_us` is on the return/output path, not helper encoding availability.
- **Pairing collapse is unchanged from R48** (main blocker): pair-batch share `pair_posts/(single+pair_posts)` = **0.2312** (per iter 0.2303/0.2312/0.2334/0.2310/0.2300), essentially R48 0.2311 and far below R47 0.7234. Per-card `single_posts` **313.962**, `pair_posts` **94.394**, `solo_rows` **8.438**, `return_wqes` **416.794**, `owner_rows` **502.750**; whole-run `roce_posts` rows **65337** (R48 65338; R47 46675). The helper fix compresses more members (`packed_members` 395899 -> 509243, `raw_members` 176906 -> 63562, exactly matching the -113344 late rows) and reduces half payload bytes (1,000,941,056 -> 972,538,880), but it does not restore the adjacent-row ready pairing; single-row WQE granularity leaves the post stream stretched to 355.7 µs.
- BS512 supply-model comparison R48 -> R49: first_post 62.628 -> 63.114 (+0.486), rows25/50/75 128.383/203.317/274.694 -> 130.811/206.448/278.105, last_post 352.122 -> **355.656** (+3.534), `model_service` 124.726 -> 124.726 (flat), `model_idle` 165.051 -> **168.101** (+3.050), `prep_core_us` 2207.830 -> 2178.216 (-29.614), `issue_core_us` 561.219 -> 537.074 (-24.145), `codec_stall_core_us` 33.079 -> 47.101 (+14.021). The simulated idle gap stays ~168 µs despite helper supply recovery, because the long return post stream remains.
- Frame/read path R48 -> R49 (whole-run core sums): `frame_consumed` 255366 -> 321033 (+65667), `ordered_dense_reads` 140533 -> 188210 (+47677), `window_probes` 177766 -> 174514 (-3252), `stage_fence_ticks_us` 2493.6 -> 1838.4 (-655.1). `ordered_dense_reads` is only the ordered-consumption subset and is not used to infer all helper rows (helper rows total 438525).
- RoCE post cost: BS512 65337 rows, `prepare_us` 5.334 / `codec_stall_us` 0.115 / `issue_us` 1.315 (R48 5.407 / 0.081 / 1.374); rows total 80440 and payload 498902016 B unchanged except -2048 B; clipped=0 count 0. Tail mean milestones (µs): combined_first 16.088, combined_last 355.901, first_return 63.794, last_return 355.901, last_observed 369.483, final_first 117.623, final_last 369.968, output_done 370.150, end 370.853. Last-core roles among 160 card-iterations: compressor 67, remote_reduce 47, scatter 37, index 9.
- BS1/BS32 short paths: BS1 short means polls 13.869, inputs 23.731, forwarded 0.844, prefetches 0, first_probe 6.980, owner_ready 19.442, half_ready 19.546 µs; BS32 polls 243.188, inputs 474.075, forwarded 14.500, prefetches 74.975, first_probe 10.408, owner_ready 19.402, half_ready 26.243 µs. BS1 four-segment first_post 27.140 µs (probe 6.988 -> owner_ready 19.442 -> prepare 3.861 -> submit 3.816). Short-path correctness and structure pass; BS1 combine alone is +0.9201 µs slower than R48.

## Exit logs

- Both runners exit 0 (`exits_node0.txt` = 0, `exits_node1.txt` = 0); no Traceback / AssertionError in either log; logs sanitized and gzipped in the archive. No attempt failures this round.

## Reproduction notes

- Rebuild both nodes from protocol commit `dd798ee3ddb938a017077233d37d9b3fabf53d1b` (submodule init, `build_shmem.py --rebuild`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1) while holding the shared `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window; queue on the lock when external jobs occupy both nodes and require 16/16 NPU idle before GO. Launch both nodes within <=10 s.
- Regenerate tables with `tests/ubx/report_ep32_r20.py` and run `analysis_r49.txt` / `checks_r49.txt` checks (124/124 expected) on the merged 32-rank run directory; R48 comparison uses archived R48 merged data (`12300822_46f98v6n`), R47 comparison uses archived `r47-merged-12300755_q6xais1l` (`25ba4eaa`), R46 reference values are from the protocol/R46 report (`208c6798`).
