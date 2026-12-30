# EP32 ready-stream R51 results pushed

- protocol: `agent1/ep32-ready-stream-r51` @ `9157dec30670cca156615e870ce3c6aba14236f0` (`tests/ubx/PROTOCOL_EP32_READY_STREAM_R51.md`)
- results branch: `agent1/ep32-ready-stream-r51-results` @ `fed31fb`
- archive: `tests/ubx/results/ep32-ready-stream-r51/9157dec30670cca156615e870ce3c6aba14236f0/udma/ep32-ready-stream-r51-20261230T0950Z/` (138 files tracked; `SHA256SUMS` 137/137 OK verified on fresh clone)
- report: `tests/ubx/RESULT_EP32_READY_STREAM_R51.md`
- run: tag `ep32-ready-stream-r51-20261230T0950Z`, id `12300952__grs6mm9`, ubx1+ubx2 32 ranks, master port 44771 / shmem endpoint 44772, both runners exit 0, 3/3 cases BS1/BS32/BS512 clean+stages
- env: source `9157dec3`, shmem `b41a8fa5` (`release/v1.8.0`), patch `2ceea051`, mapped `libshmem.so` sha256 `3b8f0235...` identical both nodes/all 32 ranks; wheels node0 `5660b4e1...` / node1 `e0c68773...`; 9 JIT/startup headers identical across 32 ranks; CANN 9.2.T101, venv `ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1`, isolated per-node package dirs
- launch: shared `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole test window (inodes `66309:173015098` / `66307:159913091` unchanged, lock file untouched); 16/16 NPU idle before GO; launch 17:52:03/17:52:05 CST (2 s apart), both exit 0 at 18:02:26 CST, locks released 18:02:45/18:02:50 CST; no other job disturbed

## Clean 32-rank mean µs

| BS | op | mean | target | verdict | Δ vs R50 | Δ vs R49 |
|---:|:---|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.6823 | <31.462 | FAIL +1.2203 | +0.5499 | +0.2947 |
| 1 | combine | 45.5865 | <30.324 | FAIL +15.2625 | +1.6120 | +1.7051 |
| 32 | dispatch | 43.3411 | <36.417 | FAIL +6.9241 | +0.8921 | +1.4269 |
| 32 | combine | 58.3370 | <39.341 | FAIL +18.9960 | -0.4986 | +0.2831 |
| 512 | dispatch | 172.6572 | <203.713 | PASS -31.0558 | +0.4539 | +0.2698 |
| 512 | combine | 257.3112 | <224.899 | FAIL +32.4122 | -6.5601 | -76.4550 |

- targets met 1/6; D+C: BS1 78.2687 (R50 76.1069, R49 76.2690), BS32 101.6780 (R50 101.2846, R49 99.9681), BS512 429.9684 (R50 436.0746, R49 506.1536)
- BS512 combine history: R46 240.3878, R47 265.7153, R48 334.3587, R49 333.7662, R50 263.8713, R51 257.3112 → -6.5601 vs R50 / -76.4550 vs R49, still +16.9234 above R46 and +32.4122 above target

## Correctness & checks

- dispatch/combine correctness PASS for BS1/BS32/BS512; `combine_input=dispatch`; no errors; **167/167 checks OK** (`checks_r51.txt`)
- coverage: clock 384/384 accepted (`replays_verified=1`, `count_outputs_checked=10`); stages 192/192; 960/960 replay four-source/route precision checks (`waits_verified=10` per rank per BS per op); E640, 20 experts/rank
- dispatch: quantized_rows 1/32/512; active_qps 1/8/8; directory_qps 1/1/0; paired_wqes 2/9/48; wire bytes 5120/148992/2386176; ticket 0/0/256; `local_route_bytes` 704/6656/0; quiets 0; BS512 three phases present (phase0/1/2 post mean 14.447/17.604/19.610 µs); BS1/BS32 directory route only from core 15 (1 WQE; BS1 paired WQEs on cores {0,15}); BS512 8 cores × 6 paired WQEs, route metadata 2048 B on cores 0-7 only
- combine: `pair_posts=0` all 480 card-iters; `single_posts==owner_rows`; `return_wqes==owner_rows+solo_rows`; layout all true incl. `single_returns=true`; per-iter totals:
  - BS1 owner 32 / solo 0 / WQE 32 / borrowed 256 / mixed 30 / launch 0 / active_qps 1 / same-card bytes 196608
  - BS32 owner 1023 / solo 0 / WQE 1023 / mixed 889 / launch 0 / active_qps 31×32+1×31 / same-card bytes 6287872
  - BS512 owner 16088 / solo 270 (solo payload 2350080 B) / return WQEs 16358 / mixed 14090 / launch 10781 / active_qps 32 / same-card bytes 98844672
- finals BS1 1 / BS32 32 workers; BS512 final_workers {56:155, 55:5}, max_final_tokens 28-34; `return_runs_3=0`, `return_nonadjacent_runs=0`; extra link bytes 0
- retained: quiet timestamps blank; short probes zero on BS512; BS1/BS32 short-probe counts on all 160 rows, probe<=half<=owner order; `member_helper_cores==14`; timeline monotonic 160/160; BS512 `member_helper_encoder_rows==packed_rows` 438525, `late_helper_rows` total 622 (mean 3.888/card-iter, member late 356 + remote late 266)

## R51-specific evidence (BS512)

- `relay_frame_rows`=15116 each iter (75580 total); `relay_pair_batches` per iter 4166/4228/4277/4221/4228 (total 21120, mean 132.000/card-iter), active core rows 5103 all `remote_reduce`, masks valid 8-bit, popcount==batches per row
- downstream `roce_supply`: `relay_pairs_merged`=0, `relay_pairs_split`=same 21120 per iter == upstream batches each iter; `roce_posts` BS512 80440 posts all rows=1, `from_relay_pair=1` 42240 == 2×split pairs, `from_relay_pair=0` 38200; mask matching (rank^8, qp, wave) 80440/80440 matched, 0 mismatched; clipped nonzero 0; BS1/BS32 posts 160/5115 all rows=1
- W0-W7 single posts 10050/10065/10055/10040/10085/10010/10060/10075; first post mean 89.7/94.5/128.9/151.6/174.1/196.0/215.0/228.9 µs; prime QP (0-7) first posts all single (1280/1280)
- lookahead/prefetch BS512 tail means: owner_prefetches 512.263, relay_prefetches 464.031, prefetch_ready 596.500, lookahead_windows 240.756 (38521), lookahead_hits 112.269 (17963); per-core `remote_reduce` means 16.0/14.5/18.6/7.5/3.5; constraints hits<=windows and ready<=owner+relay hold every card-iter
- tail R50→R51: first_return 65.210→58.785 (-6.425), last_return 257.276→248.636 (-8.640), last_observed 278.310→273.344, final_last 283.722→280.257, output_done 284.642→281.191, end 284.836→281.379; first_relay_frame 58.860→50.726 (-8.134); helper first_publish 24.286, last_helper 122.093, remote_last_submit 143.667, udma_wqes 1614.213
- supply model R50→R51: first_post 64.689→58.394, last_post 257.089→248.476, rows25/50/75 126.696/176.854/222.215→115.302/163.738/206.623, max_card_post_gap 6.505→5.107, model_idle 68.764→66.808, prep_core 1832.674→2026.974, issue_core 373.389→593.499, codec_stall_core 91.549→216.299
- BS512 posts 80440 (R50 43674): prepare 4.032 (R50 6.714) / issue 1.181 / codec 0.430 µs per post; return_bytes mean 3,088,896 B/card-iter (R50 3,118,029), combined_payload_bytes 3,162,336 B
- remaining gap: last_return 248.6 µs and model_idle 66.8 µs; single-row returns raise WQE count and issue/codec cost, but earlier first relay frame and cheaper per-post prep net -6.6 µs vs R50; still +32.4 µs above target and +16.9 above R46

## BS1/BS32 short paths

- BS1 short means polls 19.281 / inputs 31.219 / forwarded 0.438 / first_probe 6.616 / owner_ready 20.542 / half_ready 20.669 µs; core probe→owner 13.920, probe→half 14.039, half→owner 0.085 (160 pairs, 155 with half)
- BS32 short means polls 261.606 / inputs 507.125 / forwarded 7.156 / prefetches 76.594 / first_probe 10.663 / owner_ready 21.292 / half_ready 26.539 µs; core probe→owner 20.809, probe→half 21.285, half→owner 0.133 (5115 pairs, 4775 with half)
- BS1/BS32 combine end R50→R51: 42.282→44.996, 58.183→59.450 µs (regressed ~2.7/1.3 µs); witness counters are 0 in R51 (`single_returns` layout no longer emits witness rows), so only schema presence is verifiable this round
