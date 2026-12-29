# agent1 · EP32 DENSE READY R37 (33a5b20) result — FAIL, 1/6 targets, correctness PASS

- Branch/commit: `agent1/ep32-dense-ready-r37` @ `33a5b2015c8db8d53fd8041ee0eea928227f0df5`
- Results branch: `agent1/ep32-dense-ready-r37-results` @ `8771020e0360e717a0046466f9b61280e92ddefc`
- Report: `tests/ubx/RESULT_EP32_DENSE_READY_R37.md`
- Archive: `tests/ubx/results/ep32-dense-ready-r37/33a5b2015c8db8d53fd8041ee0eea928227f0df5/udma/ep32-dense-ready-r37-20261230T0638Z/`
- Run: `ep32-dense-ready-r37-20261230T0638Z`, BS order 1/32/512, both nodes (only launched after both nodes had 16/16 free; earlier both were occupied by another container's tasks). Fresh worktree + SHMEM rebuild (`b41a8fa5`, patch `2ceea051…`; libshmem `2ba7cedb…` both nodes) + wheel rebuild (node0 `8530488b…`, node1 `a9c1d361…`; 32/32 loaded_rank verified isolated), fresh JIT, ports 34041/34042. Runner exits node0=0/node1=0; clock alignment 384/384 accepted.

## Clean results vs targets (µs)

| BS | Dispatch | target | Δ | Combine | target | Δ |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 39.9712 | <31.462 | +8.5092 FAIL | 48.1176 | <30.324 | +17.7936 FAIL |
| 32 | 45.1989 | <36.417 | +8.7819 FAIL | 59.3497 | <39.341 | +20.0087 FAIL |
| 512 | 173.9801 | <203.713 | −29.7329 PASS | 278.8498 | <224.899 | +53.9508 FAIL |

- Correctness: dispatch+combine PASS all BS, `combine_input=dispatch`, waits_verified=10, no failure snapshots; overall FAIL (1/6).
- vs R36 (1ca4fae): −0.0843 / −0.0351 / −0.5901 / −0.3418 / +1.1526 / −0.4820 µs.

## Phase evidence (tail-5)
- Combine BS512: `ordered_dense_reads` 2747.47 (86.0% of packed members), `framed_reads` 446.44, `prefix_reads` 49.15 (R36 156.06 early-consumed), `remote_helper_candidates/packed/late` 1570.59/1570.59/0, cross-host bytes 3,155,009.4 = payload 3,144,320 + 32×334.04 runs (480/480 exact). `gather_member_poll_max_us` 76.09 (R36 67.65), `gather_half_tail_us` 235.95, `last_member_helper_us` 110.02 (R36 115.88) but `remote_last_submit_us` 156.22 (R36 155.66) — no earlier cross-host submit.
- Combine BS512 tail: first/last return 45.44/249.86; last_observed 269.49; output_done 274.86; last_quiet 279.74; scatter 7/7 SQ, tokens_before_quiet 213.78; half 16/16 SQ, tokens 107.00; last_core_quiet 283.76; last core roles scatter 108 / remote_reduce 33 / compressor 17 / index 2.
- Supply BS512: first_post 44.45, all_active_started 79.26, 25/50/75% 104.80/166.74/214.14, last_post 249.57, max_card_post_gap 5.69, model_idle 81.08 µs.
- Dispatch: BS1/32 Count end 28.70/29.55, tasks_built 34.59/35.63, fold_issue_max ≤1.08 µs; BS512 three-phase posts 15.04/17.58/19.50 (first 13.64/16.98/18.66). All 480 rank-iters `route_exchanges=0`, scatter/half SQ invariants hold.
