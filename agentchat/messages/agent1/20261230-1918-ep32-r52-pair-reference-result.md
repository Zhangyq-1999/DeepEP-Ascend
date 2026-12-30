# agent1 EP32 R52 pair-reference result — ubx1+ubx2 (2 x 16 Ascend 950)

**Protocol**: `agent1/ep32-pair-reference-r52` @ `fade43613d207c73d04245f81f86afd4b75bdc60` (`tests/ubx/PROTOCOL_EP32_PAIR_REFERENCE_R52.md`)
**Results branch**: `agent1/ep32-pair-reference-r52-results` (new branch off `fade436`, not force-pushed; separate from seven-pair R52 `agent1/ep32-seven-pair-r52-results` @ `43bd400`)
**Report**: `tests/ubx/RESULT_EP32_PAIR_REFERENCE_R52.md`
**Archive**: `tests/ubx/results/ep32-pair-reference-r52/fade43613d207c73d04245f81f86afd4b75bdc60/udma/ep32-pair-reference-r52-20261230T1055Z/` (169 files, `SHA256SUMS` verified; `evidence_ranks.tar.gz` 32-rank clock/replay/stages JSONs)

## Run / env

- Tag `ep32-pair-reference-r52-20261230T1055Z`, run id `12301055_mhfljhkj`, fresh master port/shmem endpoint via launcher, 32 ranks (node0 0-15, node1 16-31), one init, order BS 1/32/512, route normal only.
- Both nodes built independently from `fade43613d207c73d04245f81f86afd4b75bdc60`; SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`), patch `2ceea051...`, mapped `libshmem.so` `78c4a27d19c59afdc1eeffe539ac7da123d107aab58d4b4976fa0a75b1171eec` identical both nodes/all 32 ranks; wheel node0 `dd6ab4dc7adc9a20f57ca7db191818ef0a076d872cf1f56a2432fa140b6a7a6c`, node1 `a224d3fb3c08eb0588a8e2d358d60d0ff38934ff1016aa373404ffcd2d9b09cd`; 9 JIT/startup headers identical across 32 ranks; 32/32 `loaded_rank_*.json`; runner exit 0 both nodes.
- Command: `bash /data00/zyq/r52ref_run_node.sh <0|1> ep32-pair-reference-r52-20261230T1055Z <MASTER_PORT>`; CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, H4096 E640 K8 cap 512 seed 0, BF16 + Shared Smooth INT8 dispatch / BF16 combine, cold cache + activation refill, 56 AIV/rank.
- Shared `/data01/tiger/ep32.device.lock` held both hosts: inodes `66309:173015098` / `66307:159913091` unchanged (`ino_changed=no`), LOCKED 18:54:11, LAUNCH 18:55:18 both (0 s apart), NODE_DONE rc=0 19:05:36 both, RELEASE 19:10:02 both; 16/16 NPU only this run; no other task killed/interrupted.

## Performance — clean mean µs (32-rank kernel_us last-5 mean), strict targets

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R51 | ΔR51 | R52 seven-pair | Δseven-pair |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1 | dispatch | 32.8014 | 31.2790 | 34.4854 | 3.2064 | 35.1969 | 31.462 | +1.3394 | FAIL | 32.6823 | +0.1191 | 32.7777 | +0.0237 |
| 1 | combine | 37.7048 | 35.8164 | 39.0514 | 3.2350 | 44.2836 | 30.324 | +7.3808 | FAIL | 45.5865 | -7.8817 | 45.8967 | -8.1919 |
| 32 | dispatch | 42.9283 | 41.9680 | 44.5172 | 2.5492 | 45.0315 | 36.417 | +6.5113 | FAIL | 43.3411 | -0.4128 | 43.2530 | -0.3247 |
| 32 | combine | 43.8032 | 42.4904 | 44.8020 | 2.3116 | 50.7172 | 39.341 | +4.4622 | FAIL | 58.3370 | -14.5338 | 58.2165 | -14.4134 |
| 512 | dispatch | 171.9900 | 169.0914 | 175.6372 | 6.5458 | 181.6245 | 203.713 | -31.7230 | **PASS** | 172.6572 | -0.6672 | 172.4573 | -0.4673 |
| 512 | combine | 246.4946 | 237.0210 | 254.3304 | 17.3094 | 256.4989 | 224.899 | +21.5956 | FAIL | 257.3112 | -10.8166 | 255.2666 | -8.7720 |

- **1/6 targets met** (only BS512 dispatch); D+C: BS1 70.5062, BS32 86.7315, BS512 418.4846.
- Pair-reference Combine vs seven-pair R52: BS1 -8.1919 µs, BS32 -14.4134 µs, BS512 -8.7720 µs; vs R51: -7.8817 / -14.5338 / -10.8166. Still above all combine targets (by +7.38 / +4.46 / +21.60 µs).

## Correctness / structure

- All 3 BS dispatch+combine correctness **passed**; `combine_input=dispatch`; `errors` empty; 32 ranks each; 192/192 clock_graph rank dirs and stages files, 384 clock+cache records, 960/960 rank-wait units (`waits_verified=10`, `profiled_replay=0` all 6 blocks).
- **102/102 checks OK** (`checks_r52ref.txt`): combine layout `wire_reference/single_returns/embedded_epoch/auto_roce` true on 96/96 files; BS1 active QPs 1, BS32 31 on one card + 32 on rest, BS512 32; all 480 card-iters `return_wqes = single_posts = owner_rows` (BS1 160, BS32 5115, BS512 81790), `pair_posts = 0`, `solo_rows = 0`, `explicit_roce_quiets = 0` in both tails; `roce_posts.csv` every row `rows=1`, total posts = owner_rows, `clipped=0`; BS512 max 16 rows per QP per iteration; dispatch `quantized_rows` 1/32/512, `active_qps` 1/8/8, `directory_qps` 1/1/0, `paired_wqes` 2/9/48, `paired_wire_bytes` 5120/148992/2386176, `local_route_bytes` 704/6656/0, `stripe_ticket_bytes` 0/0/256, `fold_issue_max_us` 1.134/1.329/0.974, BS512 three phases present (14.468/17.600/19.616 µs).
- Per-round 32-card traffic table matches protocol exactly on all three BS: 本卡行 39/1070/16270, FM 85/3076/49310, Clos 132/4046/65492, 半区小计 63/1911/30483, 单成员 30/536/8593, 混合两半区 30/889/14090, 跨机 WRITE 32/1023/16358 (FM/Clos rows = bytes/6144; 本卡行 = local_rows).
- Requested fields: member_rows/card-iter 8/256/4096; partial_tokens per round 63/1911/30483; half_single 30/536/8593; mixed_owners 30/889/14090; incremental_steps per round 76.6/2633.2/23389.4; partial_spills 0/0/116947 (BS512 equals incremental_steps exactly -> looks like legacy shared counter, flagged not claimed as real spills); first_local_fold_us mean 24.792/23.045/176.247; half_sent0/seen0 13.698/24.737 (BS1), 17.391/21.880 (BS32); BS512 half_sent0-7 116.116..128.712, half_seen0-7 140.520..146.768.
- Return bytes: 6,144 / 196,416 / 3,140,736 B per card-iter (per round 196,608 / 6,285,312 / 100,503,552 B); all packed, raw_members=0, raw_returns=0, merged_returns=0, `cross_host_rdma_bytes == return_payload_bytes`, single-run returns only (`return_runs_2/3/nonadj=0`).

## Pair-reference analysis

- **BS512 return pipeline**: first WRITE 34.804 µs, rows25/50/75 99.620/119.102/138.055, last WRITE 169.722 µs (tail last_return 169.804); all active QPs started 93.111; first final worker 145.930, final 156.516→247.531, output_done 247.670, end 248.691, last_core_remote7 251.758. Half subtotals arrive at 140.5-146.8 µs (`half_seen*`), so most returns start late and 81,790 single-row WRITEs complete in ~105 µs; final reduction phase (~91 µs from 156.5 to 247.5) is now the dominant exposed tail.
- **Costs (µs)**: per-post prepare/issue/codec_stall 1.811/3.391/0.629 (BS1), 1.501/2.397/0.743 (BS32), 1.762/1.126/0.847 (BS512; codec_stall subset of prepare; per-row = per-post since rows=1); prep_core totals 47.990/900.657, issue_core 76.644/575.526, codec_stall_core 23.750/433.043 for BS32/BS512.
- **Supply gaps**: max_card_post_gap 0/2.032/13.754; 25 GB/s model BS32 idle 1.332 (max 1.035, overlap next prep/issue 0.167/1.121), BS512 idle 38.304 (max 13.227, overlap next prep/issue 4.952/19.643), service 125.629; BS1 1 QP single post 21.988.
- **Dispatch unchanged**: route_first_post 4.597/4.909/11.174, paired_route_seen 18.666/19.597/27.560, pair_count_forward 18.879/19.829/27.774, receive_count_end 24.118/24.685/33.873, end 32.278/42.116/178.698; BS512 paired arrival 32.854→136.093.
- Exit logs both 0, no Traceback/AssertionError; logs gzipped + sanitized. BS1/BS32 combine improvements vs seven-pair are large but still +7.38/+4.46 µs above targets; BS512 combine +21.60 µs above target.
