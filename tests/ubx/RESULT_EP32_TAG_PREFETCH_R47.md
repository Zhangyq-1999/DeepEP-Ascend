# EP32 R47 tag-prefetch result (ubx1 + ubx2, 2 x 16 Ascend 950)

- Protocol: `agent1/ep32-tag-prefetch-r47` @ `25ba4eaa155713455c7b25832a8be043f6405828` (`tests/ubx/PROTOCOL_EP32_TAG_PREFETCH_R47.md`)
- Results branch: `agent1/ep32-tag-prefetch-r47-results`
- Report: `tests/ubx/RESULT_EP32_TAG_PREFETCH_R47.md`
- Archive: `tests/ubx/results/ep32-tag-prefetch-r47/25ba4eaa155713455c7b25832a8be043f6405828/udma/ep32-tag-prefetch-r47-20261230T0755Z/` (`SHA256SUMS` 136 entries, all verified)
- Run: tag `ep32-tag-prefetch-r47-20261230T0755Z`, run id `12300755_q6xais1l`, master port `41771` / shmem endpoint `41772` (fresh), 32 ranks (node0 ranks 0-15, node1 ranks 16-31)
- Build (both nodes, independent dirs):
  - source `25ba4eaa155713455c7b25832a8be043f6405828`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`; patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
  - `build_shmem.py --rebuild` rc=0; actual mapped `libshmem.so` sha256 `b6221a0513c01733d262acf5fd38f7497e9935ff635267729f5df0efef35dcab` (identical on both nodes, 32 ranks single hash)
  - wheel sha256 node0 `7a8d9d6b4ac027dfccb7750e6dbdc60c88daf761e33b6bdfe98a18e2d89fa4d6` (ranks 0-15), node1 `01de199cfa7ffd53575fdaee49be2901ba03ef14ed1152ed4f4a0f56403cae39` (ranks 16-31)
  - 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`; package roots in per-node isolated temp dirs (`/data00/zyq/ep32-r47-tmp/<tag>/node{0,1}/...`)
- Command: `bash /data00/zyq/r47_run_node.sh <0|1> ep32-tag-prefetch-r47-20261230T0755Z 41771` (shmem endpoint = MASTER_PORT+1)
  - launch ubx1 15:54:35 CST, ubx2 15:54:36 CST (1s gap); both runners exit 0; all 3 cases (BS1/BS32/BS512) completed
  - host `/data01/tiger/ep32.device.lock` exclusive flock held on both nodes for the whole window (inodes 66309:173015098 / 66307:159913091 unchanged; locked 15:53:56/57, released 16:04:46/47 CST); 16/16 NPU idle on both hosts before launch, no other test running
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, cases `1 32 512`, route `normal` only, clean + stages.

## Attempt history

- Attempt 1 (`ep32-tag-prefetch-r47-20261230T0744Z`, port 36251 / endpoint 36252): failed during SHMEM init before any benchmark ran. node1 `store_net_group_engine.cpp Assert ss != nullptr` -> `aclshmemx_init_attr failed (status=-4)`; node0 `acc_tcp_server_default.cpp Failed to receive server connecting handshake` and `address in use for bind listen` on the endpoint port. Both runners exit 1; endpoint port was free before launch and no listener remained afterwards; treated as transient endpoint port conflict.
- Attempt 2 (the result above, `...T0755Z`, fresh port 41771 / endpoint 41772): full success. Both attempt logs are kept sanitized at `logs/attempt1_node{0,1}.log.gz` in the archive.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | stages | target (<) | margin | verdict | R46 | Δ vs R46 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.5798 | 31.4790 | 33.5860 | 34.5057 | 31.462 | +1.1178 | FAIL | 32.3482 | +0.2316 |
| 1 | combine | 44.2291 | 40.1464 | 48.0214 | 51.1422 | 30.324 | +13.9051 | FAIL | 43.4789 | +0.7502 |
| 32 | dispatch | 42.1315 | 40.8548 | 43.3088 | 45.0451 | 36.417 | +5.7144 | FAIL | 42.4218 | -0.2903 |
| 32 | combine | 57.8768 | 56.3726 | 59.9560 | 66.0616 | 39.341 | +18.5358 | FAIL | 54.4124 | +3.4644 |
| 512 | dispatch | 172.0152 | 166.9848 | 176.2960 | 182.0323 | 203.713 | -31.6978 | PASS | 172.5686 | -0.5534 |
| 512 | combine | 265.7153 | 262.0580 | 269.8532 | 294.4493 | 224.899 | +40.8163 | FAIL | 240.3878 | +25.3275 |

- 1/6 targets met (only BS512 dispatch); BS512 dispatch is 0.55 µs better than R46, BS32 dispatch 0.29 µs better; combines regressed vs R46 on all three sizes (BS1 +0.75, BS32 +3.46, BS512 +25.33 µs).
- D+C totals: BS1 76.8089 (R46 75.8271), BS32 100.0082 (R46 96.8342), BS512 437.7304 (R46 412.9564).
- Slowest-fastest card spread: dispatch 2.1070 / 2.4540 / 9.3112 µs, combine 7.8750 / 3.5834 / 7.7952 µs for BS1 / BS32 / BS512.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**; `combine_input=dispatch` for all three; `operator_status` dispatch/combine passed; `errors` empty; 32 ranks in every result (per protocol 960 four-source fold units = 3 cases x 32 ranks x 10 correctness repeats, all passed by harness).
- Checks: **116/116 OK** (`checks_r47.txt`), `TOTAL 116 checks, FAIL 0`:
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` 2/9/48; `paired_wire_bytes` 5120/148992/2386176; `stripe_ticket_bytes` 0/0/256; `local_route_bytes` 704/6656/0; `explicit_roce_quiets=0` on all 480 card-iterations; dispatch layout `(auto_roce, embedded_count, direct_stripes, shard_prefix)` all true (96/96 stage files).
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; combine layout `(auto_roce, embedded_epoch, ready_pairs, short_probes)` all true (96/96); per-iteration totals match protocol expectations (BS1 owner 32, solo 0, mixed 30, solo_payload 0, return_wqes 32, same-card bytes 278528, launch 0; BS32 owner 1023, solo 0, mixed 889, return_wqes 1023; BS512 owner 16088, solo 270, mixed 14090, solo_payload 2350080, launch 10781); `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single + pair + solo` hold on all 480 card-iterations; BS1/BS32 `pair_posts=0`; `return_runs_3=0` and `return_nonadjacent_runs=0` everywhere; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes` for all three sizes; BS1/BS32 RoCE quiet timestamps all blank (0 non-empty rows).
  - R47 short probes: BS1 and BS32 have `short_polls/short_inputs/short_forwarded/short_prefetches` present on all 160/160 card-iterations; card-level `short_first_probe_us <= short_owner_ready_us` 0 violations; same-rank/same-iteration/same-core paired order `probe <= half <= owner_ready` 0 violations (BS1 160 pairs, BS151 with-half 155; BS32 5115 pairs, with-half 4775); BS32 `short_prefetches` total 10189 (>0); BS1 total 0; BS512 all short-probe fields zero/blank (160/160 as expected for that path).
  - finals: `final_rows==BS` all card-iterations; BS1 final_workers=1, BS32 final_workers=32; BS512 final_workers {56:126, 55:20, 54:13, 53:1}, max_final_tokens 28-34.
  - clock: 384/384 records accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`); 192 stage files (32 ranks x 3 cases x 2 ops).
- R47 `half_tokens_before_quiet`: nonnegative everywhere; one BS512 card-iteration has nonzero half value (scatter 0, half 1), consistent with the retained URMA tail recycling path.

## R47-specific evidence

### Short probe timing (BS1 and BS32, µs)

| BS | short_polls | short_inputs | short_forwarded | short_prefetches | first_probe | owner_ready | half_ready |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 14.106 | 23.694 | 0.844 | 0 | 6.964 | 19.496 | 19.621 |
| 32 | 246.331 | 466.256 | 14.500 | 63.681 | 10.224 | 19.021 | 24.495 |

- BS1 half_ready non-empty on 155/160 card-iterations (5 blank = no half dependency); BS32 160/160.
- Same-rank/same-iter/same-core paired segments (µs): BS1 probe->owner 12.524, probe->half 12.655, half->owner 0.092 (160 pairs); BS32 probe->owner 18.145, probe->half 18.654, half->owner 0.091 (4775 with-half of 5115 pairs).
- BS32 prefetch by role (core rows; 56 cores/card-iter, 0 cores carry both roles): `remote_reduce` 5120 rows, `short_prefetches` total 10189 (4770 nonzero, mean 1.99/core-row); `scatter` 3840 rows, total 0. BS1 all 0.
- BS1 four-segment timing (core=direct_qp joined with first `roce_posts` row, 160 pairs): first probe 6.972, owner_ready 19.496, probe->owner 12.524, owner->prepare_start 0.058, prepare 4.381, PUT->submit(issue) 3.437, first_post 27.372. BS1 combine tail: combined_first/first_return 27.673, last_return 27.683, last_observed 40.641, final_last 42.717, output_done 43.099, end 43.353, end_after_output 0.254.
- BS512 short-probe fields intentionally zero/blank (long path).

### BS512 supply, pairing and per-row post cost

- `roce_posts` rows: BS1 160, BS32 5115, BS512 46675 (R46 45383, +1292). BS512 per-post mean prepare/codec_stall/issue 5.332/0.205/1.330 µs (R46 5.639/0.041/1.500); per-row normalized prepare+issue 3.866 µs vs R46 4.028 µs (-0.162 µs, per-row cost fell). `rows` distribution {1:12910, 2:33765}; wave0 {1:6364, 2:1843}; clipped 0 on all sizes.
- Pairing share (pair_posts/(single+pair_posts)) per iteration: 0.7203 / 0.7310 / 0.7251 / 0.7212 / 0.7195, mean 0.7234 vs R46 0.7725. Single posts 2616/2500/2564/2606/2624, pair posts 6736/6794/6762/6741/6732 per iteration; per card-iteration means single 80.688, pair 211.031, solo 8.438 -> return_wqes mean 300.156/card-iter (~9605/iter vs R46 mean 9349, +256 WQE/iter ~ +8 WQE/card/iter).
- Supply (mean, µs): first_post 60.514, payload25/50/75_post 106.296/155.304/198.717, rows25/50/75_post 107.844/156.095/199.012, last_post 227.952 (R46 219.160, +8.792), max_card_post_gap 6.217, model_service 124.720, model_idle 47.300 (R46 40.256, +7.044), model_max_idle 5.040, idle_overlap_next_prep 9.555, idle_overlap_next_issue 37.213, payload_bytes 3117996.8, clipped_runs 0. BS1/BS32 first_post 27.372/29.090, last_post 27.372/40.426.
- Observation (no attribution claimed): BS512 per-row post cost improved, but pairing rate fell 0.7725 -> 0.7234, adding ~256 WQEs per iteration; 25%/50%/75%/last supply milestones are all later than R46 and combine clean time is +25.33 µs.

### Frames, extra bytes, URMA/RoCE quiet

- BS512 frame fields: `framed_reads` tail mean 446.438/card-iteration (total 71430 over 160 card-iterations, all 160 nonzero; equals core-row sum of `frame_consumed`), `prefix_reads` tail mean 5.631 (total 901), `ordered_dense_reads` tail mean 1931.562 (total 309050; core-row mean 34.49), `dense_map_bytes` 7516160, `dense_payload_bytes` 2337669120. With 512B frames and H4096 short payload 8192+32 B = 17 x 512 B, each applicable short hop carries +480 B (17 frames x 512 B = 8704 B vs 8224 B); 71430 frames / 17 = 4202 applicable hops over the whole run -> about 2.02 MB extra link bytes total, ~12.6 KB/card-iteration (under 0.5% of 3.12 MB/card/iter payload). `cross_host_rdma_bytes - return_payload_bytes - solo_payload_bytes = 0` on all three sizes, so the frame packaging does not add uncounted payload bytes.
- BS1/BS32: `framed_reads=0`, `prefix_reads=0`, `ordered_dense_reads=0` (short-probe path does not use dense frames).
- Other BS512 prefetch counters (tail means per card-iteration): `owner_prefetches` 387.806, `relay_prefetches` 355.956, `prefetch_ready` 548.400, `paired_halves` 216.406 (BS1 paired_halves 0.044, BS32 0.806).
- RoCE Quiet: combine tail `last_core_quiet_us/last_quiet_us/solo_quiet_end_us/last_core_quiet_begin_us` are blank for all BS1/BS32/BS512 card-iterations; `explicit_roce_quiets=0` everywhere. URMA tails remain active only on BS512: `scatter_last_quiet_us` 272.075, `half_last_quiet_us` 282.041, dispatch mirror quiet non-empty on BS512 only; BS1/BS32 zeros.

### RoCE records & tail timeline

- `roce_posts` prepare/codec_stall/issue (mean µs): BS1 4.381/0/3.437 (160 rows), BS32 2.878/0/2.468 (5115 rows), BS512 5.332/0.205/1.330 (46675 rows); per-row prepare+issue 7.818 / 5.346 / 6.662 µs (BS512 normalized 3.866 vs R46 4.028).
- Combine tail milestones (mean over 160 card-iterations, µs, BS1/32/512): combined_first 27.673 / 29.475 / 15.881; combined_last 27.683 / 40.660 / 228.163; first_return 27.673 / 29.475 / 60.996; last_return 27.683 / 40.660 / 228.163; last_observed 40.641 / 56.787 / 277.297; final_first 42.706 / 45.618 / 116.459; final_last 42.717 / 57.590 / 284.914; output_done 43.099 / 57.988 / 286.312; end 43.353 / 58.260 / 286.534; `end_after_output` 0.254 / 0.271 / 0.221.

## Exit logs

- Both runners exit 0 (`exits_node0.txt` = 0, `exits_node1.txt` = 0); no Traceback / AssertionError / ElasticBuffer destructor warning in either log (only the informational "sharing one ElasticBuffer across 3 cases" line and one known hiroce5 attr mask note).

## Reproduction notes

- Rebuild both nodes from protocol commit `25ba4eaa155713455c7b25832a8be043f6405828` (submodule init, `build_shmem.py --rebuild`, `build_all.sh`), verify `libshmem.so`/wheel/patch hashes above before launching.
- Launch with fresh MASTER_PORT and SHMEM endpoint port (endpoint = port+1); a fresh pair avoids the attempt-1 transient bind conflict. Launch both nodes within <=10 s while holding the shared `/data01/tiger/ep32.device.lock` exclusive flock on both hosts for the whole test window.
- Regenerate tables with `tests/ubx/report_ep32_r20.py` and run `analysis_r47.txt` / `checks_r47.txt` checks (116/116 expected) on the merged 32-rank run directory; archive layout follows the R46 template with `SHA256SUMS`.
