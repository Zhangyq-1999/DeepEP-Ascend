# EP32 R61 (relay-first / half-subtotal dispatch) result — 2/6 acceptance, BS512 D/C pass

- Protocol: `agent1/ep32-relay-first-r61` @ `7633593a73303d8f0edfd17d002ed160b6dc7c78` (parent R60 `c6c35627d05c0d7c8aec770b465e0bf5bba48642`)
- Checked out doc: `tests/ubx/PROTOCOL_EP32_RELAY_FIRST_R61.md`
- Source scope: 4 files changed vs R60 — `csrc/ubx/kernels/combine_ep32.h` (relay-priority: a short-QP core with both a ready cross-host task and an undelivered local half subtotal saves the ready frame length and delivers its subtotal first, then finishes its own cross-host tail), `csrc/ubx/kernels/combine_ep32_codec.h`, `csrc/kernels/ep/dispatch.hpp` (prefix-reader unblocking), `tests/ubx/test_ep32_short_pipeline.py` + `report_ep32_r20.py` (new `short_owner_held_us` stamp). Submodule gitlinks unchanged from R60.
- Results branch: `agent1/ep32-relay-first-r61-results`
- Archive: `tests/ubx/results/ep32-relay-first-r61/7633593a73303d8f0edfd17d002ed160b6dc7c78/udma/ep32-relay-first-r61-20261231T0435Z/` (SHA256SUMS verified from a fresh remote clone via `git archive` + `sha256sum -c`)
- Run: run_id `12302135_1tlnjku0`, tag `ep32-relay-first-r61-20261231T0435Z`, EP32 2×16 H4096/E640/K8/cap512 normal seed0, dispatch shared_smooth_int8 / combine bf16, `combine_input=dispatch`, modes clean+stages, L2 spot cache flush + activation refill, clock-alignment graph; master_port 54371 / shmem endpoint 54372 (new)
- Lock: shared flock `/data01/tiger/ep32.device.lock` held on both hosts for the whole window (inodes unchanged: node0 `66309:173015098`, node1 `66307:159913091`); build+run executed inside the lock; both nodes locked 05:33:40 (+08:00), launched 05:33:51 (gap 0 s), exits 0/0 at 05:45:02, released 05:45:06 / 05:45:07. At launch `npu-smi info` showed 0 NPU processes on both hosts (external `test_dc`/`ep32-u26` had released and the shared lock was free). A PR117 rerun launcher queued earlier acquired the lock right after release; not disturbed.
- R53fix skipped per user instruction (no build/test/archive).

## Correctness & evidence

- 3/3 BS correctness `passed` (`correctness=passed`, `operator_status.dispatch/combine=passed`, `combine_input=dispatch`, `waits_verified=10/10` dispatch+combine, `profiled_replay=0`, `errors={}`)
- 32/32 ranks loaded: node0 wheel `ab7b7e35…`, node1 wheel `2a386107…`, all loaded `libshmem.so 709138cc…` (build sha256 same on both: `709138cc…`), `_C` `06f46fe6…`, `libdeepep_kernels.so` `56660d0f…`, `aclshmem_bootstrap_config_store.so` `6abf274b…`; 1 distinct 9-header JIT hash set across all 32 ranks; workers imported from isolated per-run `ep32-r61-tmp/<tag>/node{0,1}/…`
- Evidence: 384/384 `clock_alignment.json` verified (0 fail, model state `ready`, 10 valid samples each, `replay_verified`, all cores waited, no early release), 384/384 `cache.json` mode `full`, 384/384 `replay_00.json` replay verified, 192/192 `stages_00.json` valid JSON; activation refill bytes all match (dispatch 8192/262144/4194304; combine 65536/2097152/33554432); 960 four-source fold checks passed by correctness assertions; 0 clock-incomparable and 0 clipped RoCE/supply samples
- `checks_r61.txt`: 128/129 OK; the single FAIL is the informational BS1 active-core stamp-presence diagnostic (some BS1 active scatter/remote_reduce core rows do not carry every optional member/half-subtotal/cross-host stamp; active mapping and stamps that exist are listed in `analysis_r61.txt`). All correctness, invariant, dependency and evidence checks pass.
- `analysis_r61.txt` and `checks_r61.txt` included in the archive; raw merged run dir on ubx2 `/data00/zyq/r61-merged-12302135_1tlnjku0` (node runs `/data00/zyq/ep32-r61-src/benchmark-runs/12302135_1tlnjku0` on each host)

## Acceptance (clean, 32-card mean, µs; strict < target)

| BS | Operator | clean | stages | target | margin | verdict | vs R60 | vs R58 |
|---:|---|---:|---:|---:|---:|:---:|---:|---:|
| 1 | Dispatch | 32.1859 | 34.6668 | 31.462 | +0.7239 | fail | -0.3479 | -0.0859 |
| 1 | Combine | 34.1298 | 40.5430 | 30.324 | +3.8058 | fail | +0.8075 | +0.7995 |
| 32 | Dispatch | 39.6805 | 42.3749 | 36.417 | +3.2635 | fail | +0.3933 | -0.0644 |
| 32 | Combine | 44.1775 | 51.2493 | 39.341 | +4.8365 | fail | -1.6527 | +1.0478 |
| 512 | Dispatch | 172.9938 | 181.8944 | 203.713 | -30.7192 | pass | +0.4602 | +0.3447 |
| 512 | Combine | 194.1596 | 207.8336 | 200.000 | -5.8404 | pass | +0.2578 | +0.8796 |

D+C (chained, clean): BS1 66.3156 (target 61.786), BS32 83.8580 (75.758), BS512 367.1534 (403.713, pass). BS512 dispatch is still +1.9208 vs R32 reference 171.073. BS1/BS32 D+C vs R60: BS1 65.8561→66.3156 (+0.4595 vs R60, +0.7135 vs R58 65.6021), BS32 85.1174→83.8580 (-1.2594 vs R60, +0.9835 vs R58 82.8745); BS512 366.4354→367.1534 (+0.7179 vs R60, +1.2243 vs R58 365.9291).

Per-round clean means (iter 5..9, 32-card):
- BS1 D: 32.5898 / 32.3253 / 31.3963 / 32.4564 / 32.1614; C: 33.5918 / 33.9918 / 34.1983 / 34.4212 / 34.4458
- BS32 D: 40.2291 / 39.5839 / 39.0679 / 39.9834 / 39.5381; C: 44.0386 / 44.1818 / 44.3787 / 44.2304 / 44.0580
- BS512 D: 172.5156 / 172.7305 / 173.6201 / 174.2686 / 171.8342; C: 194.8632 / 193.8622 / 193.7539 / 194.5387 / 193.7802

## R61-specific checks

### Dispatch (unchanged geometry, timeline verified)

- `receive_tasks`: BS1 cores 33–40 each 1 row (160/160, `inline_prefix_rows=1` on same cores); BS32 cores 33–36=10, cores 28–32 & 37–55=9 (160/160), `inline_prefix_rows=0`, `prefix_fanout_rows` nonzero only cores 8–15 with value 0/2 (663 core-rows, total 1326); BS512 preserved 28–35=147, 36–55=146; cores 28–32 instrumented as 5 count-publish groups 160/160 (`send_count_begin/issue_end` present 800/800 each: BS1 mean 2.1557/3.2476, BS32 4.4429/5.3723, BS512 15.5255/16.5633)
- Last finisher (of 160): BS1 groups 33–36:81, 37–55:77, 8–15:2 — top cores 33(27), 38(26), 35(23), 40(21), 34(18), 37(17), 36(13), 39(13); BS32 groups 37–55:74, 8–15:42, 33–36:30, 28–32:14 — roles receive 118 / expand 42 (R60: 116/44); BS512 groups 0–7:103, 16–23:57 — roles stripe 103 / expand 57
- Tail timeline means (µs, BS1 / BS32 / BS512): `receive_count_end` 24.1682 / 24.7935 / 34.3054; `prefix_join_end` 24.1743 / 24.7996 / 34.3115; `prefix_ready` 26.5837 / 27.3849 / 36.7159; `prefix_loaded` 27.4420 / 28.5841 / 37.9159; `tasks_built` 27.8159 / 29.4160 / 39.0528; `rx_last_output` 31.0746 / 38.5278 / 164.8091; `end` 31.7461 / 39.4191 / 178.9124; `fold_issue_max` 0.7413 / 0.7332 / 0.9242
- R60→R61 dispatch tail means: BS1 receive_count_end 24.0350→24.1682, tasks_built 27.3252→27.8159, rx_last_output 30.6118→31.0746, end 31.3744→31.7461; BS32 24.5832→24.7935, 28.8628→29.4160, 38.3059→38.5278, 39.1033→39.4191 (all slightly later; count/publish and receive geometry identical to R60)
- BS512 three-phase posts all present 160/160: `rdma_phase0_post` mean 14.6704, `phase1` 17.9084, `phase2` 19.8963; worst dispatch tail BS32 rank0 iter9 (core50 receive, end 42.8080); worst BS512 rank10 iter7 (core16 expand, end 185.2610)
- Invariants 160/160 each BS: active_qps 1/8/8, directory_qps 1/1/0, paired_wqes 2/9/48, paired_wire_bytes 5120/148992/2386176, local_route_bytes 704/8192/0, quantized_rows 1/32/512, stripe_ticket_bytes 0/0/256, `explicit_roce_quiets=0`

### Combine BS32: relay priority / half-subtotal recovery

- Half-subtotal latest submit (mean over rank/iter of max `half_sent0_us`): **R61 16.6171 µs** vs R60 21.7184 (reproduces 21.71), R58 ref 15.94 — recovered 5.10 µs vs R60, 0.68 µs above R58
- Last-QP half-dependency (`rank XOR 8`, `QP XOR 16`, matched 160/160): producer `first_relay_frame_us` mean 16.0458, producer own post mean 22.3274, consumer `short_half_ready_us` mean 20.0791, consumer `short_owner_ready_us` mean 20.2957; **producer posted own RDMA before `first_relay_frame_us` = 0/160** (same analysis reproduces R60 = 72/160); no-half-input samples 0 (none zero-filled), missing-measurement 0
- `short_owner_held_us` triggered core-times = **7** (BS32 only, all `remote_reduce` cores <32; BS1/BS512 0; all other 26873 core rows blank, not zero-filled):
  - rank8/iter5 core20: held 12.747, half_sent0 +2.966, first_wqe +7.065, subtotal_post0 +7.305
  - rank8/iter7 core1: held 9.723, +6.103, +11.171, +11.428
  - rank8/iter8 core1: held 14.284, +1.571, +5.735, +6.020
  - rank8/iter9 core1: held 14.081, +1.569, +5.859, +6.116
  - rank26/iter6 core14: held 12.227, +3.822, +8.295, +8.680
  - rank26/iter6 core16: held 10.261, +4.387, +10.263, +10.654
  - rank26/iter9 core16: held 10.731, +1.873, +7.122, +7.874
  - held→subtotal delivery (`half_sent0`) mean 3.1844 / median 2.9660; held→own cross-host first WQE mean 7.9300 / median 7.1220 — the subtotal is delivered ~3.2 µs after the held event while the core's own cross-host issue is delayed ~7.9 µs, i.e. subtotal delivery is prioritized and own cross-host first issue is deferred (early subtotal delivery 1.6–6.1 µs, cross-host gap 5.7–11.4 µs)
- Last post / paired-card last receive / last output / clean (R61 vs R60, µs): BS1 18.2483/18.6398/32.8175/34.1298 vs 19.0487/19.4153/33.7543/33.3223 (Δ -0.80/-0.78/-0.94/+0.81); BS32 23.9102/24.0400/43.0793/44.1775 vs 27.4623/27.5873/44.7617/45.8302 (Δ -3.55/-3.55/-1.68/-1.65); BS512 137.3528/137.4323/197.2448/194.1596 vs 141.4249/141.5124/194.7725/193.9018 (Δ -4.07/-4.08/+2.47/+0.26)

### Combine BS32/BS1 short-path diagnostics

- BS32 short core rows: `short_polls` present 8960, nonzero 5115, mean 4.5651, max 29; `short_inputs` nonzero 5115, mean 9.07, max 64; `short_first_probe_us` mean 7.9625; `short_owner_ready_us` mean 18.6502; `short_half_ready_us` mean 18.6338 (4775 nonzero); `half_sent0_us` mean 17.8554 (8440 nonzero); `first_wqe/last_wqe` 22.1767/22.1854; `relay_member_post` 7.4548 (3815) / `direct_member_post` 8.1504 (3810); `push_end` 11.5405; `expert_first_read` 5.3263; supply p25/p50/p75 21.3489/22.2772/22.9789, `model_idle` 0.4497, `max_card_post_gap` 0.7888
- BS1 short path (active cores 1–8): producer `expert_first_read` 4.5575, `push_begin/end` 4.3864/6.6942, `member_submit0` 6.5168, `direct_member_post` 6.4918 / `relay_member_post` 6.5119; active single-line producer core pattern (1..8) 160/160; core0 `remote_reduce`: route_arrive 4.609, partial_end 19.582, half_seen0 13.897, first/last wqe 18.230/18.238, subtotal_post0 18.896; scatter cores 9/10: partial_end 11.791/12.341, first_relay_frame 11.836/—; core11: half_seen0 14.268, remote_ready_first 31.750, output_done 32.817; BS1 `short_owner_held_us` present 0; BS1 `last_post` first/p25/p50/p75/last = 15.5380/16.9940/18.0160/19.5020/22.0540
- BS32 combine scatter batch reads: `raw_members` cores 32–47 = 11 rows, cores 48–55 = 10 rows (160/160, 1280 rows at 10, 2560 rows at 11), 24 cores per rank/iter; BS1 cores 1–8 each 1 row (160/160)
- BS512 combine (compression / quarter-row supply / tail): `raw_members` 0 (no raw fallback; packed path: packed_members 73.14 per core-row, packed_returns 9.13), quarter-row supply p25/p50/p75 = 63.8571 / 90.4680 / 111.5700; `posts_after_prefetch` 388.61 (min 349 max 420); prepare 2.5128, issue 1.0987, codec_stall 0.7938, `model_idle` 11.8908, `max_card_post_gap` 3.8498; first/last WQE 43.5465/127.9824, half_sent0 138.3980, `last_post` 137.3528, `last_return` 137.4323, `output_done` 197.2448 (worst rank16 iter9 output_done 212.5540); `final_rows` 1/32/512 all 160/160
- RoCE posts: 160 / 5115 / 81790 requests for BS1/32/512, max rows per QP per card-iter 1/1/16, `rows=1` on every request, clipped=0 everywhere; combine invariants 160/160 each BS: `return_wqes==single_posts==owner_rows`, `pair_posts=0`, `solo_rows=0`, `explicit_roce_quiets=0`
- Cross-host rank XOR 16 matching: BS1 160/160, BS32 5115/5115, BS512 5120/5120; clock_incomparable=0 (384/384 aligned), clipped_samples=0

## Key observations

- R61's relay-priority fix restores BS32 Combine last-post chain: last post 27.4623→23.9102 (-3.5521), last receive 27.5873→24.0400 (-3.5473), output_done 44.7617→43.0793 (-1.6824), clean 45.8302→44.1775 (-1.6527 vs R60; +1.0478 vs R58). Half-subtotal latest submit 21.72→16.62 (vs R58 15.94); the R60 "producer posts after its first relay frame" anomaly disappears (72/160→0/160). Only 7 core-times trigger `short_owner_held_us`; subtotal is delivered ~3.2 µs after the held stamp while own cross-host issue is deferred ~7.9 µs — confirming the intended subtotal-first ordering.
- BS1 Combine internal marks are earlier than R60 (last post -0.80, last receive -0.78, output_done -0.94 µs) but clean timing is +0.8075 µs (33.3223→34.1298), so the clean regression is not explained by the measured tail marks; stages 40.5430 (R60 stages 41.5000, -0.96). BS1 Dispatch slightly better than R60 (-0.3479) but still +0.7239 over target.
- BS32 Dispatch is +0.3933 vs R60 (all tail means slightly later, count/receive geometry unchanged); clean values are within noise of R58 (-0.0644). BS512 Dispatch slightly slower than R60 (+0.4602, still +1.9208 above R32 171.073). BS512 Combine +0.2578 vs R60: last post/receive earlier by ~4.1 µs but output_done later by +2.47 µs; supply service/idle largely unchanged.
- Acceptance unchanged at 2/6: BS512 Dispatch/Combine pass with comfortable margins (-30.72 / -5.84 µs); BS1/BS32 Dispatch and Combine remain above targets (margins +0.72/+3.81/+3.26/+4.84 µs).

## Notes

- R53fix skipped per user; R54–R60 already returned; R61 is the latest uncompleted `agent1/ep32-*-rNN` protocol at scan time.
- Archive contents: `cases.json`, `summary.json`, `r61_summary.csv`, `summary.csv`, `ranks.csv`, `iterations.csv`, `dc_total.csv`, gzipped `dispatch_cores.csv.gz` / `combine_cores.csv.gz` / `roce_posts.csv.gz`, all 32 `loaded_rank_*.json`, per-case `progress_rank_*.jsonl` + `{dispatch,combine}_result.json` / `result.json`, `evidence_ranks.tar.gz` (1344 clock/cache/replay/stages JSON + metadata), `environment.json`, `checks_r61.txt`, `analysis_r61.txt`, sanitized build/run/shmem/wheel logs + exits + lock holder logs under `logs/`, and `SHA256SUMS`.
