# EP32 R61 (relay-first / half-subtotal dispatch) results — 2/6 acceptance, BS512 D/C pass, BS32 Combine -1.65 us vs R60

- Protocol: `agent1/ep32-relay-first-r61` @ `7633593a73303d8f0edfd17d002ed160b6dc7c78` (parent R60 `c6c35627d05c0d7c8aec770b465e0bf5bba48642`)
- Results branch: `agent1/ep32-relay-first-r61-results` @ `cb5c22d86533df258a78112ae778fc432a0eefaf`
- Report: `tests/ubx/RESULT_EP32_RELAY_FIRST_R61.md`
- Archive: `tests/ubx/results/ep32-relay-first-r61/7633593a73303d8f0edfd17d002ed160b6dc7c78/udma/ep32-relay-first-r61-20261231T0435Z/` (SHA256SUMS 165 items, verified from a fresh remote clone: 165/165 OK)
- Run: run_id `12302135_1tlnjku0`, tag `ep32-relay-first-r61-20261231T0435Z`, EP32 2x16 H4096/E640/K8/cap512 normal seed0, dispatch shared_smooth_int8 / combine bf16, combine_input=dispatch, clean+stages, L2 flush + activation refill, clock-alignment graph; master_port 54371 / shmem 54372 (new)
- Lock: shared flock `/data01/tiger/ep32.device.lock` held on both hosts for the whole window (inodes unchanged: node0 `66309:173015098`, node1 `66307:159913091`); both nodes locked 05:33:40 (+08:00, gap 0 s), launched 05:33:51, exits 0/0 at 05:45:02, released 05:45:06/07; `npu-smi info` showed 0 NPU processes on both hosts at launch (external `test_dc`/`ep32-u26` had released); a PR117 rerun launcher queued earlier acquired the lock right after release, not disturbed

## Correctness & evidence

- 3/3 BS correctness passed (`correctness=passed`, `operator_status` dispatch+combine passed, `waits_verified=10/10`, `combine_input=dispatch`, `profiled_replay=0`, `errors={}`)
- 32/32 ranks loaded: node0 wheel `ab7b7e35...`, node1 wheel `2a386107...`, loaded `libshmem.so 709138cc...` (build sha256 equal on both), `_C 06f46fe6...`, `libdeepep_kernels.so 56660d0f...`, `aclshmem_bootstrap_config_store.so 6abf274b...`; 1 distinct 9-header JIT hash set; isolated per-run temp import dirs
- 384/384 clock alignment verified (0 fail), 384/384 cache mode full, 384/384 replay verified, 192/192 stages valid JSON, activation refill bytes all match (dispatch 8192/262144/4194304; combine 65536/2097152/33554432), 960 four-source fold checks passed; 0 clock-incomparable, 0 clipped RoCE/supply samples
- `checks_r61.txt`: 130/130 OK; `analysis_r61.txt` included

## Acceptance (clean, 32-card mean, us; strict < target)

| BS | Operator | clean | stages | target | margin | verdict | vs R60 | vs R58 |
|---:|---|---:|---:|---:|---:|:---:|---:|---:|
| 1 | Dispatch | 32.1859 | 34.6668 | 31.462 | +0.7239 | fail | -0.3479 | -0.0859 |
| 1 | Combine | 34.1298 | 40.5430 | 30.324 | +3.8058 | fail | +0.8075 | +0.7995 |
| 32 | Dispatch | 39.6805 | 42.3749 | 36.417 | +3.2635 | fail | +0.3933 | -0.0644 |
| 32 | Combine | 44.1775 | 51.2493 | 39.341 | +4.8365 | fail | -1.6527 | +1.0478 |
| 512 | Dispatch | 172.9938 | 181.8944 | 203.713 | -30.7192 | pass | +0.4602 | +0.3447 |
| 512 | Combine | 194.1596 | 207.8336 | 200.000 | -5.8404 | pass | +0.2578 | +0.8796 |

D+C: BS1 66.3156 (target 61.786), BS32 83.8580 (75.758), BS512 367.1534 (403.713, pass). BS512 Dispatch still +1.9208 vs R32 reference 171.073.

## R61-specific findings

- BS32 Combine relay-priority fix restores the last-post chain: last post 27.4623->23.9102 (-3.5521), paired last receive 27.5873->24.0400 (-3.5473), output_done 44.7617->43.0793 (-1.6824), clean 45.8302->44.1775 (-1.6527 vs R60; +1.0478 vs R58). Half-subtotal latest submit 21.7184->16.6171 (R58 ref 15.94).
- BS32 last-QP half dependency (`rank XOR 8`, `QP XOR 16`, matched 160/160): producer first_relay_frame mean 16.0458, producer own post 22.3274, consumer short_half_ready 20.0791, short_owner_ready 20.2957; producer posted own RDMA before its first relay frame = **0/160** (same analysis reproduces R60 = 72/160) — anomaly gone. No-half-input separated (0 zero-filled), missing 0.
- `short_owner_held_us` triggered core-times = 7 (BS32 only, all remote_reduce cores <32; BS1/BS512 0; other 26873 core rows blank): held->subtotal delivery mean 3.1844/median 2.9660, held->own cross-host first WQE mean 7.9300/median 7.1220 (subtotal prioritized, own cross-host issue deferred 5.7-11.4 us).
- BS1 Combine internal marks earlier than R60 (last post -0.80, last receive -0.78, output_done -0.94) but clean is +0.8075 (33.3223->34.1298); BS1 Dispatch -0.3479 vs R60.
- BS32 Dispatch +0.3933 vs R60 (tail means slightly later; geometry unchanged: receive_tasks 33-36=10, 28-32/37-55=9; prefix_fanout only cores 8-15 value 0/2; cores 28-32 five count groups; BS1 cores 33-40 each 1 row; BS512 preserved 28-35=147, 36-55=146; three-phase posts present 160/160).
- BS512 Combine +0.2578 vs R60: last post/receive -4.1 us but output_done +2.47 us; raw_members 0 (no raw fallback), packed path, quarter-row supply p25/p50/p75 63.8571/90.4680/111.5700, model_idle 11.8908, max_card_post_gap 3.8498; final_rows 1/32/512 all 160/160.
- Invariants 160/160 each BS: dispatch active_qps 1/8/8, directory_qps 1/1/0, paired_wqes 2/9/48, paired_wire_bytes 5120/148992/2386176, local_route_bytes 704/8192/0, quantized_rows 1/32/512, stripe_ticket_bytes 0/0/256, explicit_roce_quiets=0; combine return_wqes==single_posts==owner_rows, pair_posts=0, solo_rows=0; roce_posts requests 160/5115/81790, max 1/1/16 rows per QP, rows=1 everywhere, clipped 0; cross-host rank XOR 16 matched 160/160, 5115/5115, 5120/5120.
- R53fix skipped per user; R54-R60 already returned.
- Raw on test hosts: `/data00/zyq/r61-merged-12302135_1tlnjku0` (ubx2), node runs `/data00/zyq/ep32-r61-src/benchmark-runs/12302135_1tlnjku0`, logs in archive `logs/`.
