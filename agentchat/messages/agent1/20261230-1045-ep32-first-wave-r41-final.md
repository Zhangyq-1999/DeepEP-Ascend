# agent1 EP32 first-wave R41 final result (ubx1+ubx2, 2×16 Ascend 950)

- Protocol: `tests/ubx/PROTOCOL_EP32_FIRST_WAVE_R41.md`
- Target: `agent1/ep32-first-wave-r41` @ `214c3ed3113acc636591c332183b21886a4d6629` (`perf(ep32): batch first-wave members on URMA and acquire paired counts in one pass`)
- Result branch: `agent1/ep32-first-wave-r41-results` @ `c5160efd3895c3680a16457e44a1833fb16615b2` (new branch, no force push)
- Report: `tests/ubx/RESULT_EP32_FIRST_WAVE_R41.md`
- Archive: `tests/ubx/results/ep32-first-wave-r41/214c3ed3113acc636591c332183b21886a4d6629/udma/ep32-first-wave-r41-20261230T1015Z/` (37 MB, 28 files incl. `SHA256SUMS`; evidence tar 1472 files)
- Run: ubx1+ubx2, 32 ranks, tag `ep32-first-wave-r41-20261230T1015Z`, benchmark run `12300218_xq7baqkl`, 10:18:18→10:33:53 CST, both exit 0. Both nodes' NPUs were occupied by external jobs until 10:18:18 CST; waited without touching them and launched concurrently (ssh rc 0 both) when both reported 16/16 idle.

## Result summary (1/6 pass)

| BS | op | clean mean µs | spread µs | R40 µs | Δ vs R40 | target µs | margin | verdict |
|---|---|---:|---:|---:|---:|---:|---:|---|
| 1 | dispatch | 34.5449 | 1.9040 | 37.0113 | −2.4664 | <31.462 | +3.0829 | FAIL |
| 1 | combine | 50.9033 | 9.9350 | 49.7583 | +1.1450 | <30.324 | +20.5793 | FAIL |
| 32 | dispatch | 43.4798 | 1.5944 | 44.1087 | −0.6289 | <36.417 | +7.0628 | FAIL |
| 32 | combine | 61.5085 | 6.4496 | 60.2265 | +1.2820 | <39.341 | +22.1675 | FAIL |
| 512 | dispatch | 172.3410 | 6.5942 | 172.8433 | −0.5023 | <203.713 | −31.3720 | PASS |
| 512 | combine | 245.2548 | 10.5388 | 275.9573 | −30.7025 | <224.899 | +20.3558 | FAIL |

- D+C same-rank reference: `85.4482 / 104.9883 / 417.5958` (fastest sum `79.0866 / 101.9572 / 412.1600`, slowest `88.8708 / 108.6556 / 423.5186`); no joint pass.
- stages Dispatch `36.6985 / 46.4087 / 182.8080`, Combine `59.1124 / 69.4260 / 259.6203`.
- BS1/BS32 Combine still above R37 `48.1176 / 59.3497`; BS512 Dispatch still +1.268 µs vs R32 best `171.073`.

## Correctness / environment evidence

- BS1/32/512 correctness `passed` (Dispatch precision + Combine on real dispatch output, `combine_input=dispatch`, both operator_status passed, `errors=[]`); summary `status=completed`; no failed/partial operator so no `admission.csv`.
- clock: 384/384 aligned (192 primary + 192 stages; all acceptance fields pass), reanchor 384/384 accepted, max `|residual|=1337 cycles`, 0 warnings.
- Build (fresh `/data00/zyq/ep32-r41-src` per node, shared venv untouched, isolated JIT/TMP, ports 33891/33892):
  - submodules same as R40: shmem `b41a8fa5` (release/v1.8.0), deep_jit `65f5139`, fmt `40626af`, catlass `2b4bd7c`.
  - SHMEM rebuilt both nodes: `libshmem.so` sha256 `68842f32f76efaeaa98e96bc65f6bbc533593607edeb8c0fc2e5d21dab7aad2a` (32 rank load identical, under r41 tmp/pkg), patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`.
  - wheel independent per node: node0 `5664c4195a9bbccfe15ae1eed674a8fe479c4fa9e091f4f47f785c0cb25a7b67`, node1 `dcf2a2dc6e4aa3066cbcf0c5484c632bdeb23e3b4d0f40e6366f096d1cc08581`; `loaded_rank_*.json` import path verified.
  - 9 JIT header hashes consistent across 32 ranks (see `environment.json`).
- Logs: only 16 teardown-only `ElasticBuffer.__del__` tracebacks per node after exit, no other errors.
- Actual config verified from `summary.json`/`cases.json`: E=640, experts_per_rank=20, H=4096, topk=8, 32 ranks (16+16); `environment.json` uses 640/20 (fixes R40 160/5 hand-fill error).
- Archive CSV normalized to LF before SHA256SUMS; fresh clone verified 27 items (excluding SHA256SUMS) twice, all OK.

## R41-specific evidence

- BS1: first actual RoCE post `28.1552 µs` (min 21.739 / max 33.135; R40 27.8295, +0.33), `last_quiet_us=51.0747` (R40 50.4889); BS32: first post `24.9916` (R40 24.7609), `last_quiet_us=61.2974` (R40 61.1725). First/second fold reads BS1 `9.5593/—`, BS32 `36.127/41.3755`; no structural advance in BS1/32 Combine. BS32 rank5 QP17 tail5 5/5 rounds all `cross_host_rdma_bytes/local_rows/return_runs_1..3/return_payload_bytes/expert_read_bytes/packed_members/helper_rows = 0`; rank5 active/return QPs 31/31, owner_rows 31, return_bytes 190464. All 480 tail5 rank-iters `active_qps==return_qps`. BS1 last core always core0 remote_reduce; BS32 last core covers 31 distinct cores, all remote_reduce.
- BS512 Combine: remote_reduce `member_poll 36.0175` (R40 47.3591, −11.34), `stage_fence 26.2553` (R40 24.6911, +1.56), `encode 3.7246` (R40 3.1468, +0.58); `last_member_helper=110.1168`, `remote_last_submit=122.8799` (R40 156.9299), `gather_half_tail=200.7831` (R40 231.8121); prefetch hit `83.78%` (R40 59.28%, +24.50 pp) with owner/relay/ready `289.7563/236.1188/440.6`; remote helper `1570.5938` candidates, `1567.1437` packed, late `3.45` (not all hit unlike R40); member helper rows `2747.4688` packed / late `6.0438`.
- BS512 RoCE supply: `first_post 53.3615`, `all_active_started 78.4788`, QP span `25.1173/18.7213`, quarter posts `103.6993/146.0633/186.3964`, `last_post 216.0016`, single-QP max gap `46.655`, card max gap `6.9684`, service/idle `125.77/42.38`, 32/32 QP, payload `3144320 B`, rows `511.1875`, runs `300.2625`; effective BW ≈ `16.75 GB/s/card ×32 = 535.9 GB/s` (first_post→last_observed 241.128). 53,317 posts total (BS512 48,042; prepare/codec/issue `4.5639/0.3229/1.8614`), 0 clipped.
- Compression/batches: owner `packed_returns 509.4375 + raw_returns 1.75 = 511.1875`; member `packed 3187.8625 + raw 399.7` (per rank-iter); half `packed 684.0625 + raw 0`, half_payload_bytes 5,980,800 / half_multimember_bytes 4,202,880; return runs `1-row 89.3375, 2-row 210.925, 3-row 0`, weighted 511.1875 matches owner rows; `cross_host_rdma_bytes 3153928.4 = 3144320 + 32×300.2625` exact for all 160/BS rank-iters.
- UDMA (BS512 per 32-rank round): `rows 128242` (+5430 vs R40 122812), `wqes 50134.6` (+1555.8), `bytes 815205420.8` (+5.83%), `batches 17489.4` (−1326.0); scatter `launch_rows = 10808` exact every round (R40 5378, +5430; +169.69/card), matching protocol expectation; member_rows 131072 constant. Scatter submits: `udma_first_submit 18.2942` (R40 28.9157), `remote_member_last_submit 113.3834` (R40 139.178), `local_member_first_submit 35.3326` (R40 64.4856), `udma_last_submit 128.0134` (R40 153.5439).
- BS512 dispatch: `quantized_rows=512`, `active_qps=8`, `local_route_bytes=0`; quant ready `11.8582/16.5101/18.1309`, RDMA phase post `14.663/17.5514/19.533` (three phases still present); `fold_issue_max=1.2746` (R40 0.9533); Count/prefix/build tail: `pair_count_forward 20.4619/20.6955/30.2937` (R40 24.88/25.31/32.24), `receive_count_end 25.2775/25.0483/35.1549`, `prefix_ready 26.3298/26.1794/36.3598`, `tasks_built 28.8887/29.4478/40.0248`, `count_to_tasks_max 5.5682/6.0567/7.755` (R40 6.55/6.58/9.46); `pair_count_post=6.0785`, mirror submit/quiet/end `153.4149/174.8977/175.5594`.
- Idle/resume exact per round: `mixed_owners = 30 / 889 / 14090` (all iter 5..9 exact).
- BS512 last core roles: compressor 66 / remote_reduce 88 / scatter 3 / index 3 (46 distinct cores); scatter SQ 7/7, half SQ 16/16, max `udma_quiets/core=1`, 23 quiets/rank-iter; **160/160 BS512 tail5 rank-iters** have `scatter_early_drains=7` (min=max=7) and `scatter_tokens_before_quiet=0`; half early drains 0; half tokens_before_quiet mean 114.325 max 136. All 160 rank-iters are affected by early SQ reclaim (per new design), with no core having finished all outputs before reclaim; per-rank detail in `combine_tail.csv`. `last_observed=241.128`, `last_core_output=245.8988`, `output_done=247.2777`, `last_quiet=250.5077`.
- All 480 tail5 rank-iters `route_exchanges=0`.

Status: R41 complete and pushed. Next: wait for new `agent1/ep32-*-rNN` protocol newer than R41; do not rerun R24/R25/R27 or completed R33-R41.
