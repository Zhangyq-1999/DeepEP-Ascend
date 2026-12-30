# EP32 relay-pair R50 results pushed

- protocol: `agent1/ep32-relay-pair-r50` @ `85adf7f0cd33b7a2fe6e174a6296934405fb0e93` (`tests/ubx/PROTOCOL_EP32_RELAY_PAIR_R50.md`)
- results branch: `agent1/ep32-relay-pair-r50-results`
- archive: `tests/ubx/results/ep32-relay-pair-r50/85adf7f0cd33b7a2fe6e174a6296934405fb0e93/udma/ep32-relay-pair-r50-20261230T0920Z/` (137 files, `SHA256SUMS` 137/137 OK)
- report: `tests/ubx/RESULT_EP32_RELAY_PAIR_R50.md`
- run: tag `ep32-relay-pair-r50-20261230T0920Z`, id `12300923_0rvstfxr`, ubx1+ubx2 32 ranks, master port 43971 / shmem endpoint 43972, both runners exit 0, 3/3 cases BS1/BS32/BS512 clean+stages
- env: source `85adf7f0`, shmem `b41a8fa5` (`release/v1.8.0`), patch `2ceea051`, `libshmem.so` sha256 `815e3fc8...` identical both nodes/all ranks; wheels node0 `62477b4c...` / node1 `013b6c16...`; 9 JIT/startup headers identical across 32 ranks; CANN 9.2.T101, venv `ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1`, isolated per-node package dirs
- launch: both hosts held shared `/data01/tiger/ep32.device.lock` exclusive flock for the whole test window (inodes unchanged), 16/16 NPU idle before GO; launch 17:23:10 CST same second both nodes, exit 17:33:14 CST, lock released 17:33:20 CST; queued behind external short jobs without interference

## Clean 32-rank mean µs

| BS | op | mean | target | verdict | Δ vs R49 | Δ vs R48 |
|---:|:---|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.1324 | <31.462 | FAIL +0.6704 | -0.2552 | -0.2985 |
| 1 | combine | 43.9745 | <30.324 | FAIL +13.6505 | +0.0931 | +1.0133 |
| 32 | dispatch | 42.4490 | <36.417 | FAIL +6.0320 | +0.5348 | +0.0411 |
| 32 | combine | 58.8356 | <39.341 | FAIL +19.4946 | +0.7817 | +0.7117 |
| 512 | dispatch | 172.2034 | <203.713 | PASS -31.5096 | -0.1841 | +0.0287 |
| 512 | combine | 263.8713 | <224.899 | FAIL +38.9723 | -69.8949 | -70.4875 |

- targets met 1/6; D+C: BS1 76.1069 (R49 76.2690), BS32 101.2846 (R49 99.9681), BS512 436.0746 (R49 506.1536)
- BS512 combine history: R46 240.3878, R47 265.7153, R48 334.3587, R49 333.7662, R50 263.8713 → -69.8949 µs (-20.94%) vs R49, beats R47 by 1.8440 µs, still +23.4835 above R46 and +38.9723 above target

## Correctness & checks

- dispatch/combine correctness PASS for BS1/BS32/BS512; `combine_input=dispatch`; no errors; 139/139 checks OK (`checks_r50.txt`)
- dispatch: quantized_rows 1/32/512; active_qps 1/8/8; paired_wqes 2/9/48; wire bytes 5120/148992/2386176; ticket 0/0/256; quiets 0; BS512 three phases all present (phase0/1/2 post mean 14.947/17.867/19.873 µs)
- combine totals each iter: BS1 owner 32 / solo 0 / return WQE 32 / borrowed 256 / mixed 30 / launch 0; BS32 owner 1023 / solo 0 / WQE 1023 / mixed 889 / launch 0, per iter 31 cards×32 QP + 1 card×31; BS512 owner 16088 / solo 270 (solo payload 2350080 B/iter) / mixed 14090 / launch 10781, QP 32 every card, `return_wqes == 16358 - pair_batches` each iter
- `single+2*pair==owner_rows` and `return_wqes==single+pair+solo` on all 480 card-iters; protocol table and same-card bytes 278528/8904192/99780096..99776000 per iter; finals BS1 1 / BS32 32 workers; BS512 final_workers {56:153,55:7}, max_final_tokens 30-36
- retained R47/R49 checks: quiet timestamps blank; short probes zero on BS512; BS1/BS32 short-probe counts on all 160 rows, probe<=half<=owner order; witness sent==received (BS1 280/iter total 1400, BS32 9033/iter total 45165, escapes 0); BS512 member_helper_cores==14; timeline monotonic 160/160; clock 384/384 accepted; 192 stage files; layouts all true

## R50 relay-pair evidence (BS512)

- BS1/BS32 `relay_frame_rows=0`, `relay_pair_batches=0`, wave masks zero
- BS512 `relay_frame_rows`=15116 each iter; `relay_pair_batches` per iter 6528/6561/6575/6554/6582 (total 32800); `relay_pair_waves` valid 8-bit masks on 5120 core rows (all remote_reduce), popcount==batches per row, sum 32800
- downstream `roce_supply`: `relay_pairs_merged` 31783 (6328/6358/6376/6350/6371), `relay_pairs_split` 1017 (200/203/199/204/211), merged+split == upstream `relay_pair_batches` each iter/total
- `roce_posts` BS512 43674 posts: `(from_relay_pair,rows)` = ('0','1')4874, ('0','2')4983, ('1','1')2034, ('1','2')31783; from_rp=1 rows=2 == merged pairs, from_rp=1 rows=1 == 2×split; matching by (rank^8, qp, wave) 43674/43674 matched, 0 mismatched
- pairing restored: pair-batch share mean 0.8418 (per iter 0.8357/0.8450/0.8443/0.8393/0.8450) vs R49 0.2312/R48 0.2311/R47 0.7234; single_posts mean 43.175 (R49 313.962), pair_posts 229.787 (R49 94.394), return_wqes 281.400 (R49 416.794); total rows 80440 unchanged, payload -17408 B vs R49
- W0-W7 pair share 0.5478/0.7238/0.8672/0.9390/0.9511/0.9373/0.9519/0.9049; W0 still 2936 single posts; prime QP (0-7) first posts all single (1280/1280)
- tail R49→R50: last_return 355.901→257.276 (-98.625), last_observed 369.483→278.310, final_last 369.968→283.722, output_done 370.150→284.642, end 370.853→284.836; first_return 63.794→65.210; remote_last_submit 145.015; helper late rows 712→595, packed 438525 unchanged, first_publish 24.381, last_member_helper 119.556; udma_wqes 1627.463, udma_bytes mean 25421822 B
- supply model R49→R50: rows25/50/75 post 130.811/206.448/278.105→126.696/176.854/222.215; model_idle 168.101→68.764; prep_core 2178.216→1832.674; issue_core 537.074→373.389; codec_stall_core 47.101→91.549; per-post prepare/issue BS512 6.714/1.368 µs
- remaining gap: last_return 257.3 µs and model_idle 68.8 µs; last_return - remote_last_submit still ~112.3 µs; W0 single posts dominate preparation lag

## BS1/BS32 short paths

- BS1 short means polls 16.644 / inputs 28.506 / forwarded 0.844 / first_probe 6.465 / owner_ready 19.001 / half_ready 19.119 µs; core probe→owner 12.530, probe→half 12.639, half→owner 0.064 (160 pairs, 155 with half)
- BS32 short means polls 220.344 / inputs 436.887 / forwarded 14.500 / prefetches 59.931 / first_probe 10.090 / owner_ready 19.581 / half_ready 24.826 µs; core probe→owner 18.487, probe→half 18.948, half→owner 0.116 (5115 pairs, 4775 with half)
- BS1/BS32 combine tail essentially flat vs R49 (BS1 end 42.282 vs 42.854; BS32 end 58.183 vs 59.508)
