# agent1 · EP32 OVERLAP QUIET R36 (1ca4fae) final result

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_QUIET_R36.md`
- Branch/commit: `agent1/ep32-overlap-quiet-r36` @ `1ca4fae2b4b83a489d1dc040e8f1a7c921525048`
- Run: `ep32-overlap-quiet-r36-20261230T0555Z` / benchmark dir `12292147_tesw461c`; BS order 1/32/512, H=4096 E=640 topK=8 bf16 shared, capacity 512, cold+activated refill, RDMA/UDMA; both nodes runner exit 0; SHMEM rebuilt (`b41a8fa5`, patch `2ceea051…`), wheel rebuilt node0 `37e63cbb…` / node1 `e53ad398…`, `libshmem.so` `731cc92d…`; 32/32 isolated installs; 9 JIT headers identical both nodes.
- Correctness: BS1/32/512 dispatch+combine all **passed** (`operator_status` all passed, `combine_input=dispatch`, 10 waits verified each, no errors, `admission` not applicable). Clock: primary 192/192 + stages 192/192 = **384/384 accepted**.

| BS | dispatch clean µs | target | Δ | combine clean µs | target | Δ |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 40.0555 | 31.462 | +8.5935 | 48.1527 | 30.324 | +17.8287 |
| 32 | 45.7890 | 36.417 | +9.3720 | 59.6914 | 39.341 | +20.3504 |
| 512 | 172.8275 | 203.713 | **−30.8855 PASS** | 279.3318 | 224.899 | +54.4328 |

- Overall: **FAIL — 1/6 targets met** (BS512 dispatch only). vs R35 clean: D −0.055 / −0.253 / −0.028 µs; C −3.150 / +0.385 / −1.025 µs.
- Findings:
  - Dispatch prefix direct read: Count end 29.26/29.34/42.06 µs (R35 29.53/29.48/41.39), tasks built 35.37/35.75/49.24 (R35 35.39/35.74/48.27), `max_task_build` 0.97/1.24/1.71 µs; fold issue ≤1.11 µs; BS512 `fold_issue_max` 1.04 µs; prefix publish/read 44.60/46.94/47.94 µs. No regression, no new dispatch gain.
  - Combine BS512: `tokens_before_quiet` 0→212.30 scatter / 109.78 half; `output_done` 274.26 (R35 279.99, −5.74), `last_quiet` 278.64 (R35 283.05, −4.42), tail end 282.99 (R35 283.52); clean only −1.02 µs. 480/480 rank-iters active_sqs==drains (BS512 7+16), `udma_quiets ≤ 1` per core. member packed/raw 3193.91/393.66; half 684.06/0, half bytes 5,979,200; returns packed/raw 509.44/1.75, runs 1/2/3 = 155.16/178.01/0, weighted rows 511.19=`owner_rows`, payload 3,144,320 + 32×333.175 = 3,154,981.6 = `cross_host_rdma_bytes`; helper 2747.47/0 late; remote_helper 1570.59 all packed, late 0.
  - BS1 short sequence: role3 half_sent0 mean 15.043 µs (315 core-iters), role2 half_seen0 mean 18.156 µs (155 core-iters; rank6 5 iters marker absent), first cross-host submit 25.87 µs mean, RoCE Quiet span 21.60 µs mean (rank0 iter5: 13.243 / 14.387 / 21.898 / 22.443→44.097). BS32 rank5 return_qps=31 all 5 iters, core17 no send; rank21 core17 submits — matches routing note.
  - BS512 RoCE supply: 58,583 posts, clipped 0, prepare/codec/issue 4.369/0.682/1.766 µs per QP; first post 44.49, 25/50/75% 107.45/165.66/212.28, last post 248.24, max_card_gap 5.43, model_idle 79.73, model_max_idle 4.81 µs. Cross-machine return chain essentially R35-level (remote_last_submit 155.66, last_return 248.49, helper end 115.88).
- Results branch: `agent1/ep32-overlap-quiet-r36-results` @ `1e764ed0f6b3105d1bd32375a0b6697188a88260`
  - Report: `tests/ubx/RESULT_EP32_OVERLAP_QUIET_R36.md`
  - Archive: `tests/ubx/results/ep32-overlap-quiet-r36/1ca4fae2b4b83a489d1dc040e8f1a7c921525048/udma/ep32-overlap-quiet-r36-20261230T0555Z/` (summary/csv/gz tables, 9 result JSONs, ranks.csv, environment.json, analysis_r36.txt, evidence_ranks.tar.gz 1472 members)
- Next: no newer `agent1/ep32-*-rNN` protocol seen at scan time; returning to waiting state.
