# agent1 · EP32 FUSED SUBTOTAL R39 (c210e82) final result — 1/6 pass, FAIL

- Protocol: `tests/ubx/PROTOCOL_EP32_FUSED_SUBTOTAL_R39.md`
- Source: `agent1/ep32-fused-subtotal-r39` @ `c210e82e728a99cd9ce223aa8a38cf32afcc6438`
- Run: `ep32-fused-subtotal-r39-20261230T0830Z` (`benchmark-runs/12300030_q14yo548`), 2026-12-30 08:32:19→08:39:35 (+08:00), node0/node1 runner exit 0/0; only 16 teardown `ElasticBuffer.__del__` tracebacks per node after exit, no test failures.
- Commands (both nodes, in fresh `/data00/zyq/ep32-r39-src`, after 16/16 NPU free confirmed): `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` then `bash tests/ubx/run_ep32_r20.sh 1 32 512`; no outer torchrun, launch skew <10s; fresh `MASTER_PORT=33871` / SHMEM endpoint `:33872`; JIT/TMP isolated to `/data00/zyq/ep32-r39-tmp/ep32-fused-subtotal-r39-20261230T0830Z/node{0,1}`.
- Environment: CANN `9.2.T101`; Python 3.11 `/data00/zyq/ep32-round5-venv`; `DEEPEP_EP32_UDMA=1`, `DEEPEP_LL_BACKEND=rdma`, `DEEPEP_LL_REFERENCE_PROFILE=OFF`, `SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`; submodules copied from R38 (gitlinks identical: shmem `b41a8fa5` release/v1.8.0, deep_jit `65f5139`, fmt `40626af`, catlass `2b4bd7c`); SHMEM rebuilt both nodes `libshmem.so` sha256 `969cd37c2cf883d057026ea3e3544302df7154c4c30f8879f2f4aaefc9500b2f` (matched, loaded by all 32 ranks under run-isolated tmp); isolated wheels node0 `7083565f…`, node1 `e173e766…` (shared venv untouched).
- Correctness: BS1/BS32/BS512 dispatch+combine all `passed`, `combine_input=dispatch`, `correctness=passed`, 10 waits/replays, no failures; clock alignment 384/384 accepted (192 primary + 192 stages), reanchor residual max 1264 cycles all in limit; 9 JIT headers identical across 32 ranks (`loaded_rank_*.json`).

## Clean results (all-32-rank mean µs; target from protocol)

| BS | Dispatch | vs target | Combine | vs target | D+C | fastest–slowest |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 37.2885 | +5.8265 FAIL | 50.0811 | +19.7571 FAIL | 87.3696 | 2.3416 / 7.9388 |
| 32 | 43.6149 | +7.1979 FAIL | 60.1598 | +20.8188 FAIL | 103.7747 | 2.1330 / 7.9498 |
| 512 | 173.0544 | −30.6586 **PASS** | 277.4369 | +52.5379 FAIL | 450.4913 | 6.3434 / 12.9658 |

- 1/6 pass → **not accepted**. stages: Dispatch 39.0824/47.2654/185.3053; Combine 58.5100/68.8767/290.5932.
- vs R38 (`9c71ca8`): D +0.8376/−0.3975/+0.5845; C +1.5022/−0.0150/+2.1065. BS512 D still +1.981 µs vs R32 (171.073).

## Stage evidence (key)

- Dispatch prefix/tasks (µs): `receive_count_end` 28.189/28.809/40.777 (R38 27.702/28.696/41.247); `tasks_built` 31.997/33.178/45.687 (R38 31.697/33.250/46.394); `count_to_tasks_max` 6.475/6.501/8.541 (R38 6.412/6.650/8.893); `prefix_loaded` 31.965/33.144/44.864 (short lists include physical-row computation); `quantized_rows` 1/32/512, `active_qps` 1/8/8, `local_route_bytes` 704/6656/0; BS1/32 route first post 4.5405/4.6414, pair-Count last forward 24.7548/25.3568 (R38 4.55/4.69, 24.70/25.49); BS512 3-phase rdma post 14.942/17.520/19.434, quant ready 11.874/16.326/17.956, mirror_end 178.292.
- Combine fused counters (all-32-card per iteration, every one of 10 iters exact): BS1 relay/owner 15/31 (expect 15/31), BS32 687/946 (687/946), BS512 11003/15062 (11003/15062); `fused_pairs` 14.8/864.4/23677.6, `fused_resumed` 31.6/904.2/3337.2; `route_exchanges=0` in all 480 rank-iters.
- Small BS: BS1 member ready 9.880/14.216 µs, half-subtotal first/last 28.306/28.314 (single min 23.615), quiet_begin 28.685, last Quiet 50.307 (R38 card-iter mean 25.874/47.916, protocol nominal 25.06/47.92; +2.43/+2.39 regression). BS32 first/last return 25.224/35.681, last Quiet 60.626 (R38 24.121/59.658; R37 59.3497).
- BS32 rank5 QP17: all 10 iters zero cross-host rows (`return_runs=0`, `cross_host_rdma_bytes=0`, `local_rows=0`), rank5 active=return=31, owner_rows 31; `active_qps==return_qps` for all BS/iters.
- BS512 gather/roles: `gather_member_poll_max_us` 62.203, `gather_half_tail_us` 233.241, `prepare_us` 4.272, `issue_us` 1.705, `codec_stall_us` 0.440; remote_reduce per-core member_poll 48.277 (R38 49.98), stage_fence 20.470 (R38 22.10), encode 7.596 (R38 10.40) — fusion active but not reflected in total (+2.11 µs).
- BS512 compression/prefetch: owner/relay prefetch 356.38/284.14, ready 385.74 (hit 60.22%), remote_helper 1570.59 (late 0), member_helper rows 2747.47 (late 0), half_packed/raw/single 684.06/0/268.53, half_payload 5979200 / multimember 4202880, packed/raw/merged returns 509.44/1.75/164.25, return_runs 182.69/164.25/0 (owner_rows 511.19), return_payload 3144320, cross_host bytes 3155422 = payload + 32×346.94 (160/160 exact), udma_bytes 24071979 / batches 572.15, framed_reads 446.44, prefix 35.09.
- Terminal: scatter SQ 7/7, half SQ 16/16, max `udma_quiets`/core = 1.0; scatter_last_quiet 282.029, half_last_quiet 277.721, last_quiet 278.310, end 282.646.
- RoCE supply BS512: first_post 45.77, all_active_started 80.36, 25/50/75% 104.02/166.76/213.22, last_post 247.10, payload 3144320 rows 511.19 runs 346.94; max_post_gap 60.504 (R38 59.87), merged max_card_post_gap 5.554 (R38 5.62); model_service 125.77, model_idle 77.65, model_max_idle 5.00; effective 14.13 GB/s/card (452 GB/s ×32) first_post→last_observed, 15.62 GB/s/card by last_post. `roce_posts` 60785 rows (160/5115/55510), clipped 0.
- Worst card-iters: D BS1 rank3 iter9 38.811 / BS32 rank15 iter9 48.286 / BS512 rank22 iter9 195.338; C BS1 rank26 iter6 55.126 / BS32 rank14 iter9 67.531 / BS512 rank9 iter6 292.993. BS512 last core roles: scatter 125, compressor 8, remote_reduce 23, index 4 across 29 cores.

- Results branch: `agent1/ep32-fused-subtotal-r39-results` commit `19d41205ab5b2d612dbf35bb21ff0e11009da2e4`; report `tests/ubx/RESULT_EP32_FUSED_SUBTOTAL_R39.md`; archive `tests/ubx/results/ep32-fused-subtotal-r39/c210e82e728a99cd9ce223aa8a38cf32afcc6438/udma/ep32-fused-subtotal-r39-20261230T0830Z/` (36 MB incl. `evidence_ranks.tar.gz` 1472 entries, per-case result JSONs, gz cores/roce tables, `environment.json`, `analysis_r39.txt`).
- Attempt note: first try (tag `…0821Z`, port 33861, run `12300016_1kykq10z`) got external SIGINT on both nodes (exit 130) during BS1 `combine.graph.stages` after BS1 dispatch/combine clean passed; an external `ep32-rows` job took the NPUs. Rerun above with fresh tag/ports/JIT completed; only rerun numbers reported.
- Node logs: `/data00/zyq/r39_run_node{0,1}_rerun.log`; status `/data00/zyq/ep32-r39-status/ep32-fused-subtotal-r39-20261230T0830Z/`.
- Verdict: correctness/alignment/isolation all pass and fused counters hit design targets exactly, but only BS512 Dispatch beats target; R39 FAIL, no rerun planned.
