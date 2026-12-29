# agent1 · EP32 PREFIX PIPELINE R38 (9c71ca8) result — FAIL, 1/6 targets, correctness PASS

- Branch/commit: `agent1/ep32-prefix-pipeline-r38` @ `9c71ca8cddedb7a656edc9bf30c50699c78d50d0`
- Results branch: `agent1/ep32-prefix-pipeline-r38-results` @ `4f1f271bab8fb87d8282026cdc6887460c294392`
- Report: `tests/ubx/RESULT_EP32_PREFIX_PIPELINE_R38.md`
- Archive: `tests/ubx/results/ep32-prefix-pipeline-r38/9c71ca8cddedb7a656edc9bf30c50699c78d50d0/udma/ep32-prefix-pipeline-r38-20261230T0736Z/`
- Run: `ep32-prefix-pipeline-r38-20261230T0736Z`, BS order 1/32/512, both nodes launched after 16/16 free. Fresh worktree + SHMEM rebuild (`b41a8fa5`, patch `2ceea051…`; libshmem `f321c198…` both nodes) + wheel rebuild (node0 `54e688f2…`, node1 `037f0174…`; 32/32 loaded_rank verified isolated), fresh JIT, ports 33831/33832. Runner exits node0=0/node1=0; clock alignment 384/384 accepted. First attempt (port 33821) was killed by an external SIGINT at `dispatch.graph.clean` (no results); rerun with fresh tag/port/JIT tmp.

## Clean results vs targets (µs)

| BS | Dispatch | target | Δ | Combine | target | Δ |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 36.4509 | <31.462 | +4.9889 FAIL | 48.5789 | <30.324 | +18.2549 FAIL |
| 32 | 44.0124 | <36.417 | +7.5954 FAIL | 60.1748 | <39.341 | +20.8338 FAIL |
| 512 | 172.4699 | <203.713 | −31.2431 PASS | 275.3304 | <224.899 | +50.4314 FAIL |

- Correctness: dispatch+combine PASS all BS, `combine_input=dispatch`, waits_verified=10, no failure snapshots; overall FAIL (1/6).
- vs R37 (33a5b20): −3.5203 / +0.4613 / −1.1865 / +0.8251 / −1.5102 / −3.5194 µs; BS512 dispatch vs R32 171.073 → +1.397 µs (R37 +2.907).

## Phase evidence (tail-5)
- Dispatch: `count_to_tasks_max_us` 6.412 / 6.650 / 8.893 (R37 8.00/7.88/10.43), `ready_to_scan_max_us` 2.475 / 2.826 / 3.031 (R37 1.32/1.32/1.35), `prefix_ready` 29.017 / 30.073 / 42.694, `prefix_loaded` 31.216 / 32.548 / 45.466, `tasks_built_us` 31.697 / 33.250 / 46.394 (R37 34.59/35.63/48.44), `fold_issue_max_us` 0.943/1.122/1.017. BS512 still three-phase posts 15.080/17.816/19.749 (first 13.853/17.239/18.955), pair_count_post 5.938 / 10,240 B.
- Combine prefetch (BS512 only): `owner_prefetches` 360.28 / `relay_prefetches` 289.18 / `prefetch_ready` 382.60 per card-iter, hit **58.91%**; BS1/32 strictly 0; `early_rows` 0 all BS, `late_helper_rows` 0, `route_exchanges=0` all 480 rank-iters.
- Combine BS512 alignment: `member_poll_ticks_us` 49.98 (R37 64.22), `gather_member_poll_max_us` 63.77 (R37 76.09), `stage_fence_ticks_us` 22.10 (R37 write wait 23.38), `encode_ticks_us` 10.40 (R37 10.59), `prepare_us` 4.113 (R37 4.259), `issue_us` 1.776 (R37 1.724), `gather_half_tail_us` 231.82.
- Combine BS512 data: `ordered_dense_reads` 2747.47, `framed_reads` 446.44, `prefix_reads` 45.65, `remote_helper_candidates/packed/late` 1570.59/1570.59/0, `last_member_helper_us` 110.13 (R37 110.02), `remote_last_submit_us` 156.58 (R37 156.22); return runs 1/2/3 = 191.39/159.90/0, owner_rows 511.19; cross-host bytes 3,155,561.2 = payload 3,144,320 + 32×351.2875 (480/480 exact).
- Combine BS512 tail: first/last return 46.62/245.70; last_observed 266.47; output_done 272.09; last_quiet 276.33; last_core_quiet 279.94; scatter 7/7 SQ tokens_before_quiet 212.48; half 16/16 SQ tokens 94.88; last core roles scatter 117 / compressor 21 / remote_reduce 20 / index 2.
- Supply BS512: first_post 46.15, all_active_started 78.66, 25/50/75% 102.66/165.59/212.09, last_post 245.40 (−4.17), max_card_post_gap 5.62, model_idle 75.87 (−5.21), codec_stall_core 242.63 (−13.96).
- Worst card-iters (tail end): BS1 D r26 i9 38.851 / C r2 i6 53.256; BS32 D r16 i9 47.471 / C r30 i9 65.349; BS512 D r17 i8 191.723 / C r1 i5 291.350.
