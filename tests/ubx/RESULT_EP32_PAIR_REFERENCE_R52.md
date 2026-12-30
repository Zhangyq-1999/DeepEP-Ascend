# EP32 R52 pair-reference result (ubx1 + ubx2, 2 × 16 Ascend 950)

- Protocol: `agent1/ep32-pair-reference-r52` @ `fade43613d207c73d04245f81f86afd4b75bdc60` (`tests/ubx/PROTOCOL_EP32_PAIR_REFERENCE_R52.md`)
- Results branch: `agent1/ep32-pair-reference-r52-results`
- Report: `tests/ubx/RESULT_EP32_PAIR_REFERENCE_R52.md`
- Archive: `tests/ubx/results/ep32-pair-reference-r52/fade43613d207c73d04245f81f86afd4b75bdc60/udma/ep32-pair-reference-r52-20261230T1055Z/` (169 files, `SHA256SUMS` verified against git-tracked content)
- Run: tag `ep32-pair-reference-r52-20261230T1055Z`, run id `12301055_mhfljhkj`, fresh MASTER_PORT/shmem endpoint via launcher (`MASTER_ADDR` redacted in logs, `DEEPEP_SHMEM_ENDPOINT=MASTER_PORT+1`), 32 ranks (node0 ranks 0–15 on ubx1, node1 ranks 16–31 on ubx2)
- This is the independent reference variant requested by the protocol; it is archived separately from the already-returned seven-pair R52 (`agent1/ep32-seven-pair-r52` @ `6a1d568`), and the two versions are not mixed in any statistics.

## Build & environment

- Source `fade43613d207c73d04245f81f86afd4b75bdc60` (verified identical both nodes, independent clean checkouts `/data00/zyq/ep32-r52ref-src`, independent wheel dirs `/data00/zyq/r52ref-wheels-node{0,1}`, isolated JIT cache `/data00/zyq/ep32-r52ref-tmp/<tag>/node{0,1}`).
- SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); EP16 patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; `build_shmem.py --rebuild` rc=0 on both nodes; mapped `libshmem.so` sha256 `78c4a27d19c59afdc1eeffe539ac7da123d107aab58d4b4976fa0a75b1171eec` taken from actually imported isolated `.libs/libshmem.so` (identical on all 32 ranks).
- Wheels: node0 `dd6ab4dc7adc9a20f57ca7db191818ef0a076d872cf1f56a2432fa140b6a7a6c` (16 ranks), node1 `a224d3fb3c08eb0588a8e2d358d60d0ff38934ff1016aa373404ffcd2d9b09cd` (16 ranks); each node's 16 `loaded_rank_*.json` report the matching wheel SHA and package roots under its own isolated temp dir.
- 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json` present; package roots under `/data00/zyq/ep32-r52ref-tmp/ep32-pair-reference-r52-20261230T1055Z/node{0,1}/`.
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, world 32, H4096 E640 K8 cap 512, normal seed 0, BF16 input + Shared Smooth INT8 dispatch, BF16 combine, cold cache + activation refill only, 56 AIV/rank, `SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`.
- Command (both nodes): `bash /data00/zyq/r52ref_run_node.sh <0|1> ep32-pair-reference-r52-20261230T1055Z <MASTER_PORT>`; launcher runs `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` then `bash tests/ubx/run_ep32_r20.sh 1 32 512`, one initialization, order BS 1 → 32 → 512 on both nodes, StaticKernel + ACLGraph, SuperKernel off.
- Runner exit codes: node0 `0`, node1 `0` (`logs/exits_node{0,1}.txt` and `logs/r52ref_run_node{0,1}.log.gz` `R52 reference runner exit=0`).
- Shared lock `/data01/tiger/ep32.device.lock`: inode `66309:173015098` (node0) / `66307:159913091` (node1) unchanged before lock, at launch, and at release (`ino_changed=no`); LOCKED 18:54:11 CST both hosts, LAUNCH 18:55:18 CST both hosts (0 s apart), NODE_DONE rc=0 19:05:36 CST both hosts, RELEASE 19:10:02 CST both hosts. 16/16 NPU occupied only by this run once launched; no other task was running, killed, or interrupted.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean; stages in brackets)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R51 | Δ vs R51 | R52 seven-pair | Δ vs seven-pair |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1 | dispatch | 32.8014 | 31.2790 | 34.4854 | 3.2064 | 35.1969 | 31.462 | +1.3394 | FAIL | 32.6823 | +0.1191 | 32.7777 | +0.0237 |
| 1 | combine | 37.7048 | 35.8164 | 39.0514 | 3.2350 | 44.2836 | 30.324 | +7.3808 | FAIL | 45.5865 | -7.8817 | 45.8967 | -8.1919 |
| 32 | dispatch | 42.9283 | 41.9680 | 44.5172 | 2.5492 | 45.0315 | 36.417 | +6.5113 | FAIL | 43.3411 | -0.4128 | 43.2530 | -0.3247 |
| 32 | combine | 43.8032 | 42.4904 | 44.8020 | 2.3116 | 50.7172 | 39.341 | +4.4622 | FAIL | 58.3370 | -14.5338 | 58.2165 | -14.4134 |
| 512 | dispatch | 171.9900 | 169.0914 | 175.6372 | 6.5458 | 181.6245 | 203.713 | -31.7230 | PASS | 172.6572 | -0.6672 | 172.4573 | -0.4673 |
| 512 | combine | 246.4946 | 237.0210 | 254.3304 | 17.3094 | 256.4989 | 224.899 | +21.5956 | FAIL | 257.3112 | -10.8166 | 255.2666 | -8.7720 |

- **1/6 targets met** (BS512 dispatch only). Clean 32-rank kernel mean must beat each target independently; no netting of dispatch against combine. Independent-constructed combine and instrumented timings do not enter the verdict.
- D+C (real chained, both correctness passed): BS1 70.5062 µs, BS32 86.7315 µs, BS512 418.4846 µs (`dc_total.csv`).
- Per-rank mean distribution (clean, across 32 ranks): BS1 dispatch P50 32.8511 / P90 33.5355 / P99 34.3675, combine P50 37.7283 / P90 38.6376 / P99 39.0149; BS32 dispatch P50 42.6993 / P90 43.7418 / P99 44.3580, combine P50 43.7541 / P90 44.4904 / P99 44.7796; BS512 dispatch P50 172.1910 / P90 173.7735 / P99 175.4091, combine P50 247.3276 / P90 252.8767 / P99 254.1740.
- Last-5 measured iterations (clean, cluster mean per iteration): BS1 dispatch 32.623/32.716/33.039/32.801/32.827, combine 37.350/37.421/37.843/38.102/37.808; BS32 dispatch 42.611/43.495/43.059/42.969/42.508, combine 43.556/43.990/43.776/43.850/43.844; BS512 dispatch 172.355/172.341/170.983/171.951/172.320, combine 246.406/245.721/245.815/247.452/247.079.
- Worst card-iteration (single rank × iteration sample): BS1 dispatch rank17 iter0 41.303 µs, combine rank30 iter7 43.888 µs; BS32 dispatch rank1 iter1 46.362 µs, combine rank13 iter3 46.198 µs; BS512 dispatch rank22 iter6 183.707 µs, combine rank28 iter9 269.282 µs.

## Correctness & structure

- All three BS: dispatch and combine correctness **passed**; `operator_status` dispatch/combine passed; `combine_input=dispatch`; `errors` empty; 32 ranks in every result. No failure snapshots or diagnosis replays.
- Coverage: 192/192 clock_graph rank directories (32 ranks × 3 cases × 2 ops), 192/192 `stages_00.json`, 384 clock+cache records, 960 rank-wait units (`waits_verified=10`, `profiled_replay=0` for all 6 BS×op clean+stages result blocks). Dispatch four-source fold/route/length/FP32-weight/quantization checks and combine BF16 checks passed in every replay.
- Checks: **102/102 OK** (`checks_r52ref.txt`, `TOTAL 102 checks, FAIL 0`).
- Combine layout on 96/96 stages files: `wire_reference=true`, `single_returns=true`, `embedded_epoch=true`, `auto_roce=true`.
- Combine active QPs: BS1 1 on every card; BS32 per card-iteration 31 cards × 32 + 1 card × 31 (matches protocol); BS512 32 on every card.
- Return accounting (all 480 card-iterations):
  - `return_wqes = single_posts = owner_rows` exactly: BS1 160, BS32 5115, BS512 81790 (summed over 160 card-iterations); `pair_posts = 0`, `solo_rows = 0` all three BS.
  - `roce_posts.csv`: every post has `rows=1`; total posts 160 / 5115 / 81790 equal owner_rows; `clipped=0` on all rows.
  - BS512: max rows per QP per iteration = 16, max posts per QP per iteration = 16, total 81790 posts (511.19/card-iter), payload total 502,517,760 B (3,140,736 B/card-iter); per-iteration owner_rows 16358 × 5 = 81790.
  - `explicit_roce_quiets = 0` in both dispatch_tail and combine_tail for all 480 card-iterations; RoCE quiet timestamps blank.
- Per-round (32-card) traffic table vs protocol expectations (measured from `combine_cores.csv`; FM/Clos rows = bytes/6144, 本卡行 = local_rows):

| BS | 规约核 / 发送核 | 本卡行 | FM 行 | Clos 行 | 半区小计 | 其中单成员 | 混合两半区 | 跨机 WRITE |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 / 55 | 39 | 85 | 132 | 63 | 30 | 30 | 32 |
| 32 | 32 / 24 | 1070 | 3076 | 4046 | 1911 | 536 | 889 | 1023 |
| 512 | 32 / 24 | 16270 | 49310 | 65492 | 30483 | 8593 | 14090 | 16358 |

  All seven columns match the protocol table exactly on all three BS (no divergence).
- Requested Combine fields: `member_rows` per card-iteration mean 8 / 256 / 4096 (per round 256 / 8192 / 131072; = 8 members × own tokens); `partial_tokens` per round 63 / 1911 / 30483; `half_single` 30 / 536 / 8593; `mixed_owners` 30 / 889 / 14090; `incremental_steps` per round 383/5=76.6 / 13166/5=2633.2 / 116947/5=23389.4; `partial_spills` 0 / 0 / 116947 (BS512 value equals `incremental_steps` exactly, so it looks like the legacy shared counter rather than an independent spill measurement — flagged, not claimed as real spills per protocol note about uncollected historical helper fields). `first_local_fold_us` mean 24.792 / 23.045 / 176.247 µs.
- Half-region timestamps: BS1 has only `half_sent0_us` 13.698 / `half_seen0_us` 24.737 µs; BS32 only lane0 sent 17.391 / seen 21.880 µs; BS512 all 8 lanes populated: sent0–7 = 116.116 / 116.903 / 118.150 / 121.053 / 123.805 / 124.797 / 126.515 / 128.712 µs, seen0–7 = 139.874 / 141.443 / 144.364 / 146.768 / 140.520 / 142.117 / 143.652 / 145.837 µs (observation includes polling and K-prefix waiting, not physical arrival).
- Bytes/lines actually returned per card-iteration: member rows 8 / 256 / 4096; return payload 6,144 / 196,416 / 3,140,736 B (32-card per-round 196,608 / 6,285,312 / 100,503,552 B); `packed_members = member_rows`, `raw_members = 0`, `packed_returns = return_wqes`, `raw_returns = 0`, `merged_returns = 0`; `cross_host_rdma_bytes == return_payload_bytes` (extra link bytes 0); `return_runs_1 = return_wqes` and `return_runs_2/3/nonadjacent = 0` (all same-card WRITEs single-run, no pairing).
- Combine FM/Clos first/last submit and return timeline (means, µs relative to card entry): BS1 FM 7.057→7.068, Clos 7.124→7.134, first return 22.369, last return 22.378, first local fold 24.792, first final worker 22.999, final 35.967→35.975, output_done 36.106, end 36.486; BS32 FM 7.831→12.958, Clos 7.506→13.611, first return 19.262, last return 24.562, first local fold 23.045, first final worker 16.833, final 32.841→42.256, output_done 42.386, end 42.907; BS512 FM 20.807→142.960, Clos 18.990→146.537, first return 35.228, last return 169.804, first local fold 176.247, first final worker 145.930, final 156.516→247.531, output_done 247.670, end 248.691, `last_core_remote7_us` 251.758. BS512 first/last return are single-WRITE per token; no pairing/solo.

## Dispatch (unchanged from R51 / seven-pair; re-measured on same run)

- `route_first_post_us` 4.597 / 4.909 / 11.174; `paired_route_seen_us` 18.666 / 19.597 / 27.560; `pair_count_forward_us` 18.879 / 19.829 / 27.774; `receive_count_end_us` 24.118 / 24.685 / 33.873; card `end_us` 32.278 / 42.116 / 178.698 (means, µs).
- `quantized_rows` 1 / 32 / 512 (per card), `active_qps` 1 / 8 / 8, additional `directory_qps` 1 / 1 / 0; per-card cross-host WRITE `paired_wqes` 2 / 9 / 48, `paired_wire_bytes` 5120 / 148992 / 2386176; `stripe_ticket_bytes` 0 / 0 / 256; `local_route_bytes` 704 / 6656 / 0; `fold_issue_max_us` 1.134 / 1.329 / 0.974 (issue/back-pressure only, not time-to-complete); `explicit_roce_quiets = 0`.
- BS512 three transport phases present on all 160 card-iterations: `rdma_phase0_post_us` 14.468, `rdma_phase1_post_us` 17.600, `rdma_phase2_post_us` 19.616, `after_submit_exposed_us` 0.570 µs.
- Dispatch paired arrival (BS512): `paired_first_arrive_us` 32.854, `paired_last_arrive_us` 136.093 µs.

## Supply / post analysis

- Every combine RoCE WRITE is a single-row same-card POST (`rows=1`, pair_posts=0, solo_rows=0). Per-post cost (row-count = post-count on BS512; per-row = per-post): BS1 prepare 1.811 / issue 3.391 / codec_stall 0.629 µs; BS32 prepare 1.501 / issue 2.397 / codec_stall 0.743 µs (row cost = total prep_core 47.990 / 31.97 rows = 1.501 µs, issue 76.644 / 31.97 = 2.397); BS512 prepare 1.762 / issue 1.126 / codec_stall 0.847 µs (prep_core total 900.657 µs / 511.19 rows, codec stall is a subset of prepare, not additive; issue includes MTE3 ordering/SHMEM construction/wait/submit).
- Supply timeline (µs, per card): BS1 first=last post 21.988 (1 QP, 1 row); BS32 first 18.858, rows25/50/75 21.180/21.916/22.533, last 24.435, all active QPs started 24.435; BS512 first 34.804, rows25/50/75 99.620/119.102/138.055, payload25/50/75 equal to rows25/50/75 (uniform row bytes), last 169.722, all active QPs started 93.111.
- Supply gaps (per-card max adjacent QP-combined post gap): BS1 0, BS32 2.032, BS512 13.754 µs. Single-card 25 GB/s model (`finish = max(finish, post_us) + payload/25000`, counting only gaps between first and last post): BS1 model_service 0.246 / idle 0 / max idle 0; BS32 service 7.857 / idle 1.332 / max idle 1.035, idle∩next_prep 0.167 / idle∩next_issue 1.121; BS512 service 125.629 / idle 38.304 / max idle 13.227, idle∩next_prep 4.952 / idle∩next_issue 19.643 µs. BS512's largest gaps align with codec/exposed preparation windows (`codec_stall_core_us` 433.043, prepare core total 900.657, issue core total 575.526 µs) and the member/half-prefix wait (half_seen lanes 140–147 µs vs first return 35.228 µs and last return 169.8 µs): much of the return stream starts late because half-region subtotals arrive around 140–147 µs, then 81,790 single-row WRITEs finish by ~170 µs.
- BS512 BS-level tail decomposition: first final worker 145.930 µs (after half subtotals ~140–147 µs), final fold 156.516→247.531 µs, output_done 247.670 µs, card end 248.691 µs — the final reduction phase is now the dominant exposed tail rather than WRITE issue itself.

## Commands & references

- Build/run scripts: `logs/r52ref_build_node.sh`, `logs/r52ref_run_node.sh`; sanitized logs `logs/r52ref_{run,build,wheel,shmem_build}_node{0,1}.log.gz`; lock records `logs/lock_holder_node{0,1}.txt`; exits `logs/exits_node{0,1}.txt`.
- Merge: node0 `benchmark-runs/12301055_mhfljhkj` + node1 rank 016–031 evidence; report command `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r52ref_summary.csv` (rc=0).
- Archive root contains: `cases.json`, `summary.json`, `summary.csv`, `ranks.csv`, `r52ref_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `case_0000{0,1,2}/normal/{progress_rank_*.jsonl,dispatch_result.json,combine_result.json,result.json}`, `loaded_rank_*.json`, `environment.json`, `analysis_r52ref.txt`, `checks_r52ref.txt`, `evidence_ranks.tar.gz` (clock/replay/stages JSONs for 32 ranks), `logs/`, `SHA256SUMS`.
