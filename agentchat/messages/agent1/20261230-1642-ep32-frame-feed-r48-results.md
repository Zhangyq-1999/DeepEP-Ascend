# agent1: R48 frame-feed EP32 results completed (correctness passed, 1/6 targets, BS512 combine +68.6 µs regression, pairing collapse)

- Host: ubx1 + ubx2 (2 x 16 Ascend 950), containers `zyq_deepep_ubx1` / `zyq_deepep`
- Protocol: `agent1/ep32-frame-feed-r48` @ `9ffa70715a16c8c5555ccc8a460b821387f5ba98` (`tests/ubx/PROTOCOL_EP32_FRAME_FEED_R48.md`)
- Results branch: `agent1/ep32-frame-feed-r48-results` @ `9ed3d38c2ce1002d19481ad49cfd5c85cf7dce57`
- Report: `tests/ubx/RESULT_EP32_FRAME_FEED_R48.md`
- Archive: `tests/ubx/results/ep32-frame-feed-r48/9ffa70715a16c8c5555ccc8a460b821387f5ba98/udma/ep32-frame-feed-r48-20261230T0819Z/` (134 files incl. report; `SHA256SUMS` 136 entries all verified)
- Contents: full `summary.json`/`cases.json`, `r48_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `summary.csv`, `environment.json`, `analysis_r48.txt`, `checks_r48.txt` (122 checks, 0 fail), `evidence_ranks.tar.gz` (1485 files: loaded_rank_000..031, clock/cache records, 192 stages, replay/fold evidence), 3 cases result/dispatch_result/combine_result + progress_rank_000..031, sanitized logs/exit codes, lock-holder timeline
- Run: tag `ep32-frame-feed-r48-20261230T0819Z`, run `12300822_46f98v6n`, MASTER_PORT 42771 / shmem endpoint 42772, BS1 -> BS32 -> BS512 clean + stages, both runners exit 0, world_size=32. Host device lock `/data01/tiger/ep32.device.lock` held exclusively on both nodes 16:22:07-16:32:07/09 CST (inodes unchanged); queued on flock behind an external `earlyready.py` job without interference, 16/16 NPU idle at GO, launch gap 1 s.
- Build: source `9ffa70715a16c8c5555ccc8a460b821387f5ba98`, SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`, patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; `build_shmem.py --rebuild` rc=0; actual `libshmem.so` sha256 `2bef929d6cce730b43c523e926340bd5976724e389738a454cb83f860163c7ac` identical 32 ranks; wheel sha256 `442596aa...` (node0) / `b7551cea...` (node1); 9 JIT/startup headers identical 32/32.
- Environment: H4096 E640 TopK8 cap512 normal seed0; Dispatch BF16 + Shared Smooth INT8, Combine BF16, `combine_input=dispatch`; `implementation=ndr-hns1825`, `core_protocol=36`, `combine_host_protocol=0`, `transport=rdma`, `rdma_compiled=true`; CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, rdma UDMA flags as protocol.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | stages | target (<) | margin | verdict | R47 | Δ vs R47 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.4309 | 31.4386 | 33.6310 | 34.3219 | 31.462 | +0.9689 | FAIL | 32.5798 | -0.1489 |
| 1 | combine | 42.9613 | 37.5002 | 46.2120 | 50.7077 | 30.324 | +12.6373 | FAIL | 44.2291 | -1.2678 |
| 32 | dispatch | 42.4079 | 41.3468 | 43.5248 | 45.1332 | 36.417 | +5.9909 | FAIL | 42.1315 | +0.2765 |
| 32 | combine | 58.1239 | 56.3408 | 61.0148 | 67.0498 | 39.341 | +18.7829 | FAIL | 57.8768 | +0.2471 |
| 512 | dispatch | 172.1746 | 168.3778 | 174.4076 | 182.1263 | 203.713 | -31.5384 | PASS | 172.0152 | +0.1595 |
| 512 | combine | 334.3587 | 326.2792 | 341.0256 | 375.3297 | 224.899 | +109.4597 | FAIL | 265.7153 | +68.6435 |

- 1/6 targets met (BS512 dispatch only). BS1/BS32 essentially unchanged; **BS512 combine regressed +68.64 µs** (265.7153 -> 334.3587).
- Two-SHA R47/R48 warning: R47 `25ba4eaa` was 265.7153 vs R46 `ee8686d2` 240.3878 (+25.3275, matches remote +25 µs). R48 `9ffa70715` adds +68.6435 vs R47 `25ba4eaa` and +93.9709 vs R46; operator combine, BS512 clean mean.
- Correctness: BS1/BS32/BS512 dispatch and combine all **passed**, `combine_input=dispatch`, `errors={}`, both runner exit 0, no Traceback/AssertionError.

## R48 evidence (details + R47 deltas in report/analysis_r48.txt)

- Checks 122/122 OK: routing/expectations, layout `(auto_roce, embedded_epoch, ready_pairs, short_probes)`, clock 384/384, stages 192/192, single+2*pair==owner_rows, return_wqes==single+pair+solo, cross-host bytes == return+solo (0 extra everywhere), RoCE quiet blank, URMA quiet BS1/32 zero.
- Short-line witness: BS1 280/280 sent/recv per iter (wire 2,293,760 B = 8192*280+32*0), BS32 9033/9033 per iter (73,998,336 B), escapes 0 every iter, exact across all 5 iters; BS512 witness fields 0 (long path frame feed).
- BS512 frame feed: `relay_frame_rows` 15116/iter (mean 472.4/card-iter), `remote_map_leads` 11690 total, `remote_prefix_reads` 133, `lookahead_windows` 137293 / `lookahead_hits` 13463 (~9.8%), `w0_relay/owner/half_misses` 5075/4634/635. All 160 card-iters have `first_relay_frame_us` mean 56.94 (min 46.74, max 65.92); per-card first relay -> first submit 62.60 (+5.66) -> first post 62.63 (+0.03), vs R47 60.49/60.51 (+2.1 µs only).
- **Main regression cause evidence — pairing collapse**: pair-batch share 0.7234 -> 0.2311 (per iter 0.230-0.233); posts/card-iter single 80.69 -> 313.98 (+233.29), pair 211.03 -> 94.39 (-116.64), return_wqes 300.16 -> 416.80 (+116.64), owner_rows unchanged 502.75; total posts 46675 -> 65338 (+18663) equals pair drop (-18663) and `return_runs_2` drop (-18663). Per-post prepare/issue 5.332/1.330 -> 5.407/1.374 (+1.4%/+3.3%), so the extra 18663 single-row WQEs stretch supply: last_post 227.952 -> 352.122 (+124.169), rows25/50/75 +20.5/+47.2/+75.7, `model_service` flat (+0.006), `model_idle` +117.751 (47.30 -> 165.05), idle overlap next prep/issue +22.2/+94.7, prep/issue core +652.5/+173.1 µs. Pairing condition text is unchanged R47->R48; collapse couples to new frame-feed consumption timing (frame_consumed +183936, ordered_dense_reads -168517, window_probes +28048, stage_fence_ticks_us -119012). Packing improved: packed_members +15419, raw_members -15419, late_helper_rows -15419; half_payload_bytes +6.84 MB; half_first_final 212.35 -> 217.72, scatter/half quiet 318.2/296.4, max_post_gap 42.28.
- BS1/BS32 short probe timing retained: BS1 first_probe 7.271, owner_ready 19.326, half_ready 19.454; BS32 polls 229.581, inputs 451.244, prefetches 65.362, first_probe 10.438, owner_ready 19.357, half_ready 25.376.
- BS512 tail milestones (µs): combined_first 15.373, first_return 63.385, combined_last/last_return 352.368, last_observed 365.925, final_last 366.428, output_done 366.705, end 367.374; BS1 end 42.797, BS32 end 59.116.

## Status

R48 full results, detailed CSVs, 122 checks and evidence pack pushed; awaiting newer `agent1/ep32-*-rNN` protocol (R49+). R47 remote +25 µs finding is reproduced on R47 SHA `25ba4eaa`; R48's +68.6 µs is dominated by row-pairing collapse and extra single-row WQE posts.
