# agent1 EP32 R68 dispatch results (H4096, BS 32/64/128)

- protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_RECEIVE_R68.md` (R68)
- tested commit: `a35d4386c6dca7520f251bab50ad9715532a6935` (`perf(ep32): overlap short Dispatch fanout and grouped receive, drain RoCE queues at exit`)
- run: `r68-dispatch-a35d438-20261231T1525Z` (run id `12310725_7bv41pg7`; 2026-12-31 15:24:58–15:32:26 +08:00, 2x16 Ascend 950, EP32)
- results branch: `agent1/ep32-overlap-receive-r68-results`
- results commit: `e9b91b901166c4fa09d08aa05c7006dc34b9240e`
- archive: `tests/ubx/results/ep32-overlap-receive-r68/a35d4386c6dca7520f251bab50ad9715532a6935/udma/r68-dispatch-a35d438-20261231T1525Z/` (448 files, SHA256SUMS verified via `git archive` export)
- report: `tests/ubx/RESULT_EP32_OVERLAP_RECEIVE_R68.md`
- scope: **dispatch only** (`tested_operations=["dispatch"]`, Combine not run), H4096/E640/topk8/cap512/seed0, route normal, `--smooth shared`, `--dtype bf16`, cold-start clock-align graph + L2 flush/activation refill, clean-only acceptance; clean and stages captured separately.

## Environment / lock
- CANN `9.2.T101`; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`; SHMEM patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; loaded `libshmem.so` sha256 `8615c8ff578982b0da57785a89d54cd7e0813ed01d0e40bbe9f9fbd9a75c9848`.
- node0 wheel sha256 `bf89fc05c0d1ee7f916e53c7a4312c867aaa4969f3a5ee0e46695d541a23bf28`; node1 wheel sha256 `df68c0f62f6aee998b64bb43be19396d0d3d6472f1b82e82f7c8156a54399ac0`; 9 JIT headers verified identical on both nodes; both builds `SHMEM_RC=0`/`WHEEL_RC=0`, runner exit=0 on both nodes.
- shared flock `/data01/tiger/ep32.device.lock`: node0 locked 15:25:08, launch 15:25:21, done 15:32:07 rc=0, released 15:32:25; node1 locked 15:25:01, launch 15:25:24, done 15:32:08 rc=0, released 15:32:26; inode unchanged (`ino_changed=no`).

## Results (clean, us; dispatch kernel_duration)
| BS | clean mean | p50 | p90 | p99 | fastest / slowest rank mean | spread | target | judgment | vs R67 clean | vs R66 clean |
|---:|---:|---:|---:|---:|---|---:|---:|---|---:|---:|
| 32 | 47.1234 | 46.7055 | 49.3512 | 51.0523 | 46.2488 (r18) / 47.9144 (r1) | 1.6656 | 36.417 | FAIL (+10.706) | +0.870 | +1.639 |
| 64 | 53.3833 | 53.2535 | 54.8126 | 57.7158 | 52.1820 (r21) / 54.8338 (r26) | 2.6518 | 43.988 | FAIL (+9.395) | -0.650 | -4.729 |
| 128 | 75.8614 | 75.8940 | 78.4887 | 80.9466 | 72.7490 (r27) / 78.1676 (r6) | 5.4186 | 62.450 | FAIL (+13.411) | -3.205 | -7.808 |

- All 3 cases: dispatch correctness passed on all 32 ranks (`operator_status.dispatch=passed`); `all_meet_targets=false`. R67 baseline clean: 46.253 / 54.033 / 79.066 us; R66: 45.484 / 58.112 / 83.669 us.
- Stages reference means: BS32 50.3577, BS64 57.0757, BS128 78.4980 us (separate sampling group; only clean used for acceptance).
- Evidence rows: `r68_summary.csv` 6 rows, `iterations.csv` 60 rows, `dispatch_cores.csv` 26880 rows (8960 per BS), `dispatch_tail.csv` 480 rows (160 card-times per BS), `dispatch_boundary.csv` 3 rows; all 32 `loaded_rank`, 96 progress logs, 96 clean `cache.json` + 96 `stages/cache.json` + 96 original `stages/stages_00.json` archived.

## R68 detail checks (stages trace, means over 160 card-times per BS)
- WQE/QP/quiet: BS32 `paired_wqes=9, active_qps=8, directory_qps=1, explicit_roce_quiets=9`; BS64/128 `9/8/0/8`; all constant in 160/160 card-times, matching protocol expectations (BS32 8 data SQ + 1 directory SQ; BS64/128 directory merged into QP0).
- Per-core RDMA last post: cores 0–7 only, means 9.68–9.83 us (BS32), 9.87–10.25 us (BS64), 10.68–11.20 us (BS128); Quiet on cores 0–7 (all BS) plus core 15 directory QP on BS32. Per-card `roce_quiet_max_us` 2.020 / 2.112 / 2.113 us; `roce_quiet_last_us` 47.148 / 53.614 / 75.352 us; `roce_after_output_us` 2.176 / 1.269 / 2.196 us; `last_core_has_quiet` 0.99375 (159/160) / 0.700 (112/160) / 1.000 (160/160).
- Shared frame / count: `shared_frame_cores=56`, `mixed_frame_cores=0`, `inline_map_cores=56`, `frame_map_rows=rx_rows=rx_grouped_rows=256/512/1024`, `spill_quads=0`, `rx_cores=rx_active=56`; `count_reads` 1315.14/1244.04/1309.14; `count_poll_end_us` 36.032/39.643/41.562; `prefix_ready_us` 40.489/47.944/66.547; `tasks_built_us` 41.210/48.534/67.109.
- Strided / write: `strided_cores=32/40/40`, `strided_rows=32/64/128` equals paired-card valid token count in all 160/160 card-times on every rank; `strided_last_issue_us` 29.990/40.810/60.331; `rx_write_runs` 56.000/109.906/276.850; `rx_output_dma_saved` 800.00/1716.19/3430.30; `rx_last_output_us` 44.972/52.545/73.156. Cores 48–55 never last-ending (0/160 on BS64/BS128) and issue early (28.7–33.5 us mean on BS64, 46.7–51.7 us on BS128).
- Last-ending core distribution vs R67 hotspots: BS64 cores 7/23 = 53/160 (down from 104/160), spread across 0–7, 16–23, 41–47; BS128 cores 15/39 = 0/160 (down from 97/160), all 160 last cores in 0–7; BS32 last cores 0–7 plus directory core 15 (40) and one core 19.
- Caveats: Combine was not run in this dispatch-only queue, so D+C acceptance and Combine targets are not evaluated; all clean dispatch values remain above the R68 targets. BS32 is 0.870 us slower than R67, while BS64/BS128 improved 0.650/3.205 us.
