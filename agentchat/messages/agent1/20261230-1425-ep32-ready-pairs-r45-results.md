# agent1: R45 ready-pairs EP32 results completed (BS1/32/512 passed, 1/6 targets met)

- Host: ubx1 + ubx2 (2 x 16 Ascend 950), container `zyq_deepep_ubx1` / `zyq_deepep`
- Protocol: `agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87` (`tests/ubx/PROTOCOL_EP32_READY_PAIRS_R45.md`)
- Results branch: `agent1/ep32-ready-pairs-r45-results` @ `25fcbd5e6280b228182204604df8785157e72ef8`
- Report: `tests/ubx/RESULT_EP32_READY_PAIRS_R45.md`
- Archive: `tests/ubx/results/ep32-ready-pairs-r45/8469d6b7cee35557dd124ce9d8cba74ce0577e87/udma/ep32-ready-pairs-r45-20261230T1405Z/` (`SHA256SUMS` 133 entries, all verified; text files LF-normalized before hashing)
- Build reused (unchanged, re-verified on both nodes):
  - SHMEM `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`, patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`, `build_shmem.py --rebuild` rc=0
  - libshmem.so sha256 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d` (both nodes)
  - wheel sha256 node0 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`, node1 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`
  - 9 JIT header hashes identical across all 32 ranks; 32/32 `loaded_rank_*.json` present
- Command: `bash /data00/zyq/r45_run_node.sh <0|1> ep32-ready-pairs-r45-20261230T1405Z 35419` (shmem endpoint 35420 = MASTER_PORT+1, fresh port)
  - launch ubx1 14:01:52 CST, ubx2 14:01:57 CST (5s gap), run `12300602_ii9rw1cu`, both runner exit 0
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`, `HCCL_SOCKET_IFNAME=eth1`, `SPOT_CACHE_LIB` from moe-comm-bench; plan followed BS 1 32 512, clean + stages.
- Predecessors: 4 earlier attempts (`…1324Z` / `…1330Z` / `…1339Z` / `…1344Z`) aborted at init by concurrent external ep32-grid jobs (SIGTERM), no data. Attempt 5 ran in a clean window with both nodes 16/16 idle and no external launcher.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | stages | target (<) | margin | verdict | R44 | Δ vs R44 |
|---:|:---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.3889 | 30.8390 | 34.4168 | 35.2368 | 31.462 | +0.9269 | FAIL | 32.5347 | -0.1458 |
| 1 | combine | 42.1031 | 37.8532 | 45.1706 | 51.7524 | 30.324 | +11.7791 | FAIL | 41.5307 | +0.5724 |
| 32 | dispatch | 43.1849 | 42.0240 | 44.5250 | 45.3855 | 36.417 | +6.7679 | FAIL | 43.3657 | -0.1808 |
| 32 | combine | 54.2832 | 52.3842 | 57.3136 | 62.7175 | 39.341 | +14.9422 | FAIL | 54.6989 | -0.4157 |
| 512 | dispatch | 172.1504 | 169.0490 | 174.8094 | 179.6826 | 203.713 | -31.5626 | PASS | 172.7837 | -0.6333 |
| 512 | combine | 243.9100 | 238.8984 | 248.6928 | 259.3437 | 224.899 | +19.0110 | FAIL | 252.2374 | -8.3274 |

- 1/6 targets met (BS512 dispatch); BS512 combine gained 8.33 µs vs R44 but is still 19.0 µs above target.

## Correctness & structure

- Correctness: BS1/BS32/BS512 dispatch and combine **passed**, `combine_input=dispatch` for all three, 32 ranks in every result.
- Checks: **74/74 OK** (`checks_r45.txt`), including
  - dispatch: `quantized_rows` 1/32/512; `active_qps` 1/8/8; `paired_wqes` 3/17/48; `paired_wire_bytes` 5152/149248/2386176; `local_route_bytes` 704/6656/0; `explicit_roce_quiets=0`.
  - combine: `active_qps==return_qps`; `route_exchanges=0`; `explicit_roce_quiets=0`; totals per iteration match expected owner/solo/mixed/borrowed/solo_payload (BS1 owner 32, solo 0, wqes 32, mixed 30, borrowed_rows 256, launch 0; BS32 owner 1023, solo 0, wqes 1023, mixed 889, borrowed 0, launch 0; BS512 owner 16088, solo 270, mixed 14090, solo_payload 2350080, launch 10781); `single_posts + 2*pair_posts == owner_rows` and `return_wqes == single_posts + pair_posts + solo_rows` on all 480 card-iterations; BS1/BS32 `pair_posts=0`; `return_runs_3=0` and `return_nonadjacent_runs=0` everywhere; `cross_host_rdma_bytes == return_payload_bytes + solo_payload_bytes`.
  - R45 pairing: BS512 double-row batch share (pair/(single+pair)) 0.6694 / 0.6598 / 0.6846 / 0.6668 / 0.6684 (mean 0.6698); `return_runs_2` nonzero only on BS512.
  - flags: dispatch layout `auto_roce=true`, `embedded_count=true`, `direct_stripes=true`; combine layout `auto_roce=true`, `embedded_epoch=true`, `ready_pairs=true` (all 96 stage files per op).
  - clock: 384/384 acceptance accepted (`records_complete`, `all_cores_waited`, `no_early_release`, `replays_verified=1`, `count_outputs_checked=10`).

## Phase evidence (BS1 -> BS32 -> BS512, single init)

- BS1 dispatch.check 14:04:44, combine.graph.clean started 14:07:06; BS32 dispatch.check 14:08:55; BS512 combine.graph.clean 14:11:02; `complete` written 14:11:24 CST.
- Combine tail timeline means (µs, BS1/32/512): combined_first 28.860/26.448/14.370; first_return 28.860/26.448/57.383; last_return 28.868/35.016/219.654; last_observed 41.550/53.652/241.747; final_last 42.877/54.042/247.208; output_done 43.620/54.228/248.859; first_final_worker 4.845/23.399/91.359; stage_fence_ticks (core mean) 0.038/1.799/13.476.
- BS512 early drain/quiet (core mean µs): `scatter_early_drains` 6.944, `scatter_last_quiet_us` 245.227, `scatter_quiet_max_us` 14.117, `half_last_quiet_us` 250.153, `half_first_final_us` 194.345; BS1/BS32 zero. Last-role counts: BS1 `final`x160; BS32 `scatter`x160; BS512 `compressor`x93, `scatter`x31, `remote_reduce`x21, `index`x15.
- BS512 helpers/prefetch (per iteration / core mean): `member_helper_packed_rows` 2740.781, `member_helper_late_rows` 13.756, `remote_helper_candidates` 1563.906, `remote_helper_packed` 1555.487, `remote_helper_late` 8.419; `owner_prefetches` 5.128, `relay_prefetches` 4.193, `prefetch_ready` 7.942, `paired_halves` 3.999, `window_ready_slots` 58.679.
- RoCE: `roce_posts` rows 160/5115/48175 (vs R44 BS512 80440); BS512 prepare/codec_stall/issue 5.131/0.242/1.367 µs (vs R44 3.338/0.523/1.277), clipped=0. BS512 supply: first_post 56.733, payload25/50/75_post 104.161/146.644/188.188, last_post 219.473, max_card_post_gap 5.801, model_service 124.753, model_idle 42.077, model_max_idle 4.292, idle_overlap_next_prep 9.916, idle_overlap_next_issue 31.676.
- Note: after `complete`, all 32 workers printed `Exception ignored in ElasticBuffer.__del__: TypeError` at interpreter shutdown; runners exited 0 and no result/clock/accuracy data was affected.

## Status

R45 finished and archived; all evidence pushed. Waiting for newer `agent1/ep32-*-rNN` protocol (R46+); R42 remains skipped, no other protocol restarted.
