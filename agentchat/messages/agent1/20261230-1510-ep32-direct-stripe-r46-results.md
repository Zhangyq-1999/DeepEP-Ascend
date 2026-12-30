# agent1: R46 direct-stripe EP32 results completed (BS1/32/512 passed, 1/6 targets met)

- Host: ubx1 + ubx2 (2 x 16 Ascend 950), container `zyq_deepep_ubx1` / `zyq_deepep`
- Protocol: `agent1/ep32-direct-stripe-r46` @ `208c6798abb5fdfcf85d8a09ed7483f955ad14df` (`tests/ubx/PROTOCOL_EP32_DIRECT_STRIPE_R46.md`)
- Results branch: `agent1/ep32-direct-stripe-r46-results` @ `b378255fdcbac666c46f49cf5d8797effda89d72`
- Report: `tests/ubx/RESULT_EP32_DIRECT_STRIPE_R46.md`
- Archive: `tests/ubx/results/ep32-direct-stripe-r46/208c6798abb5fdfcf85d8a09ed7483f955ad14df/udma/ep32-direct-stripe-r46-20261230T0651Z/` (`SHA256SUMS` 134 entries, all verified against committed blobs; all 135 archive files tracked; text files LF-normalized before hashing)
- Build (fresh independent dirs, re-verified on both nodes):
  - source `208c6798abb5fdfcf85d8a09ed7483f955ad14df`; SHMEM `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`; patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; `build_shmem.py --rebuild` rc=0
  - actual mapped libshmem.so sha256 `36de08d373e6d80a3e149a7af1172d60abcfa9fdc9659e7bfbd868253448f3af` (identical on both nodes)
  - wheel sha256 node0 `1a12ccd35842fe1965c0e80357d6205198286aa94ad8a0a79ba963f4d63bf7c7` (ranks 0-15), node1 `50a5e8664c1592bf1a8597b18ffb3df32fb15a415e63b2a7022d5c9dc145c23b` (ranks 16-31)
  - 9 JIT/startup header hashes identical across all 32 ranks; 32/32 `loaded_rank_*.json` present; package roots in per-node isolated temp dirs
- Command: `bash /data00/zyq/r46_run_node.sh <0|1> ep32-direct-stripe-r46-20261230T0651Z 35741` (shmem endpoint 35742 = MASTER_PORT+1, fresh port)
  - launch ubx1 14:50:30 CST, ubx2 14:50:31 CST (1s gap), run `12300651_gkc9noko`, both runner exit 0; `complete` written 14:57:49 / 14:59:00 / 15:00:16 CST (BS1/32/512)
  - held host `/data01/tiger/ep32.device.lock` exclusive flock on both nodes for whole window (inodes 173015098 / 159913091 unchanged), released 15:01:22 CST
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, `HCCL_SOCKET_IFNAME=eth1`, `SPOT_CACHE_LIB` from moe-comm-bench; plan/run `1 32 512`, clean + stages.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | stages | target (<) | margin | verdict | R45 | Δ vs R45 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.3482 | 31.6732 | 33.4486 | 34.8139 | 31.462 | +0.8862 | FAIL | 32.3889 | -0.0407 |
| 1 | combine | 43.4789 | 39.0400 | 47.7432 | 52.9390 | 30.324 | +13.1549 | FAIL | 42.1031 | +1.3758 |
| 32 | dispatch | 42.4218 | 40.9564 | 43.5802 | 45.0518 | 36.417 | +6.0048 | FAIL | 43.1849 | -0.7631 |
| 32 | combine | 54.4124 | 52.3154 | 57.6638 | 62.8029 | 39.341 | +15.0714 | FAIL | 54.2832 | +0.1292 |
| 512 | dispatch | 172.5686 | 169.8536 | 177.4288 | 182.2429 | 203.713 | -31.1444 | PASS | 172.1504 | +0.4182 |
| 512 | combine | 240.3878 | 236.4950 | 243.3184 | 255.8407 | 224.899 | +15.4888 | FAIL | 243.9100 | -3.5222 |

- 1/6 targets met (BS512 dispatch); BS512 combine improved 3.52 µs vs R45. D+C: BS1 75.8271 (R45 74.4920), BS32 96.8341 (97.4681), BS512 412.9564 (416.0604).

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**, `combine_input=dispatch` for all three, 32 ranks in every result.
- Checks: **84/84 OK** (`checks_r46.txt`), including
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` **2/9/48**; `stripe_ticket_bytes` **0/0/256**; `paired_wire_bytes` **5120/148992/2386176**; `local_route_bytes` 704/6656/0; `explicit_roce_quiets=0` on all 480 card-iters.
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; totals per iteration match expected owner/solo/mixed/borrowed/solo_payload (BS1 owner 32, solo 0, wqes 32, mixed 30, borrowed_rows 256, launch 0; BS32 owner 1023, solo 0, wqes 1023, mixed 889, borrowed 0, launch 0; BS512 owner 16088, solo 270, mixed 14090, solo_payload 2350080, launch 10781); `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single_posts + pair_posts + solo_rows` on all 480 card-iterations; BS1/BS32 `pair_posts=0`; `return_runs_3=0` and `return_nonadjacent_runs=0` everywhere; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes`.
  - BS512 pairing: double-row batch share (pair/(single+pair)) 0.7640 / 0.7773 / 0.7697 / 0.7720 / 0.7794 (mean 0.7725, R45 0.6698); `return_wqes` totals 9390 / 9322 / 9361 / 9349 / 9311 (R45 9907/9963/9820/9922/9913), equal to 16358 - pair batches.
  - BS512 first-batch format: QP0-7 first post all single (rows2 share 0.0000, mean first post 64.630 µs); QP8-31 first post 70.29% double-row (mean rows 1.703, mean first post 66.562 µs); wave=0 double-row share 2699/7351 posts = 36.72%.
  - finals: `final_rows==BS` all card-iters; BS1 final_workers=1 max_final_tokens=1; BS32 final_workers=32 max_final_tokens=1; BS512 final_workers=56 (160/160), max_final_tokens {30:1, 32:14, 34:81, 36:56, 38:8}.
  - flags: dispatch layout `auto_roce=true`, `embedded_count=true`, `direct_stripes=true`; combine layout `auto_roce=true`, `embedded_epoch=true`, `ready_pairs=true` (96/96 stage files each).
  - clock: 384/384 acceptance accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`).

## Phase evidence (BS1 -> BS32 -> BS512, single init)

- BS512 dispatch remains 3-phase: `local_route_bytes=0`, `rdma_phase0/1/2_post` 15.005/18.131/20.129 µs; `paired_route_seen` 28.219, `pair_count_forward` 28.435, `receive_count_end` 34.122, `paired_first/last_arrive` 33.060/136.190, `end` 179.309. `fold_issue_max_us` 0.893/1.089/0.878 (BS1/32/512).
- Combine tail timeline means (µs, BS1/32/512): combined_first 29.893/27.409/14.491; first_return 29.893/27.409/59.228; last_return 29.901/36.538/219.354; last_observed 42.816/53.857/243.022; final_last 44.283/54.435/246.638; output_done 44.837/54.628/247.211; first_final_worker 4.567/23.594/92.383; stage_fence_ticks (core mean) 0.029/1.750/11.980.
- BS512 early drain/quiet (core mean µs): `scatter_early_drains` 7.000, `scatter_last_quiet_us` 240.289, `scatter_quiet_max_us` 14.064, `half_early_drains` 15.994, `half_last_quiet_us` 235.146, `half_first_final_us` 195.812, `end_after_output_us` 0.698 (BS1/32 0.280/0.309). Last-role counts: BS1 `final`x160; BS32 `remote_reduce`x119, `scatter`x41; BS512 `compressor`x53, `remote_reduce`x77, `scatter`x30.
- BS512 roles: `scatter` `launch_rows` 10781/iter (53905 total, matches expected); `half_merged_runs` from `compressor` 3875.8/iter + `index` 466.6/iter. Helpers/prefetch: `member_helper_packed_rows` 2740.781/iter, `late` 10.463, `remote_helper_candidates` 1563.906, `packed` 1557.487, `late` 6.419; core mean `owner_prefetches` 5.093, `relay_prefetches` 3.905, `prefetch_ready` 7.851, `paired_halves` 3.917, `window_ready_slots` 70.944, `late_helper_rows` 0.187.
- RoCE: `roce_posts` rows 160/5115/45383 (BS512 down from R45 48175; rows dist single 10326 / double 35057), clipped=0; prepare/codec_stall/issue 5.838/0/4.069, 3.033/0/2.802, 5.639/0.041/1.500 µs; per-row prepare+issue 9.906/5.835/4.028 µs (BS512 R45 3.892). BS512 supply: first_post 58.458, payload25/50/75_post 104.445/146.763/188.587, rows25/50/75 105.579/147.581/188.934, last_post 219.160, max_card_post_gap 4.907, model_service 124.730, model_idle 40.256, model_max_idle 3.587, idle_overlap_next_prep 6.173, idle_overlap_next_issue 33.982.
- Exit logs: both runners exit 0; **no** Traceback/AssertionError and **no** ElasticBuffer destructor warnings (R46 recycle fix verified).

## Status

R46 finished and archived; all evidence pushed. Waiting for newer `agent1/ep32-*-rNN` protocol (R47+); R42 remains skipped, no other protocol restarted.
