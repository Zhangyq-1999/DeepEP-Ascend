# EP32 shared Smooth INT8: actual matrix results for Round3 smooth-int8 branch

- Time: 2026-12-28 10:19 CST (02:19 UTC)
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md`
- Tested code: `agent1/ep32-rsi-round3-smooth-int8-fix` @ `f56403114f2399fd1dec1f71052c0249013964ca` (Round3 `agent1/ep32-rsi-round3-smooth-int8` @ `0489b30` + smooth payload/metadata fix; all `result.json` record `source_revision=f5640311...`)
- This is the actual measured result report for the Round3 smooth-int8 matrix; it is being pushed now without waiting for the H4096/B448 timeout fix.

## Setup

- EP32 on ubx1 + ubx2 (16 ranks per node, 32 ranks total), one process per rank, one shared `ElasticBuffer` across all cases.
- Command: `tests/elastic/test_ep_r3fix.py --dispatch-only --backend rdma --num-processes 16 --num-nodes 2 ... --num-max-tokens-per-rank 512 --num-topk 8 --num-experts 640 --dtype bf16 --smooth shared --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --warmup 5 --num-iters 10 --perf-tail 5`, route `normal`, M=512.
- Cache variant: fresh JIT cache compiled from `f564031` on both nodes. H3840 smooth cache dir `dispatch.cf9173b8b7cd8516b0087412d5b7b267`; H4096 smooth cache dir `dispatch.3fa45f8db638db56a82837c7ec02ecaa`. StaticKernel enabled, SuperKernel disabled, ACLGraph enabled. `test_ep_low_latency.py` sets profiler `l2_cache=False` and exposes no explicit L2-flush option, so this matrix is the no-explicit-L2-flush variant.
- Metrics are pooled over the perf-tail 5 samples per rank of the 10 graph iterations (32 ranks x 5 = 160 samples per completed case), from `dispatch.mean_kernel_us/p50_kernel_us/p90_kernel_us/p99_kernel_us`.

## Completed cases (all correctness passed)

| Case | H | B | correctness | mean (us) | p50 (us) | p90 (us) | p99 (us) | rank-mean min/med/max (us) | slowest rank | JIT shape key |
|---:|---:|---:|---|---:|---:|---:|---:|---|---:|---|
| 0 | 3840 | 1 | passed | 64.13 | 64.12 | 65.55 | 66.40 | 62.78 / 64.07 / 65.45 | 23 | `dispatch_body<32, 512, 7680, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 1 | 4096 | 1 | passed | 64.42 | 64.33 | 65.83 | 66.81 | 63.22 / 64.42 / 66.02 | 23 | `dispatch_body<32, 512, 8192, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 2 | 3840 | 32 | passed | 71.41 | 71.33 | 72.41 | 73.78 | 70.64 / 71.41 / 72.36 | 0 | `dispatch_body<32, 512, 7680, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 3 | 4096 | 32 | passed | 72.20 | 72.00 | 73.51 | 75.52 | 71.19 / 72.17 / 73.54 | 18 | `dispatch_body<32, 512, 8192, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 4 | 3840 | 128 | passed | 116.35 | 116.18 | 117.93 | 118.88 | 114.78 / 116.25 / 117.60 | 6 | `dispatch_body<32, 512, 7680, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 5 | 4096 | 128 | passed | 117.30 | 117.17 | 119.13 | 120.89 | 115.86 / 117.40 / 118.45 | 7 | `dispatch_body<32, 512, 8192, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 6 | 3840 | 256 | passed | 171.03 | 171.06 | 174.62 | 176.67 | 168.76 / 171.04 / 173.45 | 10 | `dispatch_body<32, 512, 7680, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 7 | 4096 | 256 | passed | 171.81 | 171.67 | 175.25 | 176.80 | 169.50 / 171.92 / 173.32 | 28 | `dispatch_body<32, 512, 8192, 8, 640, 56, 221184, 16, false, true, true, true>` |
| 8 | 3840 | 448 | passed | 247.65 | 247.38 | 250.90 | 252.84 | 245.72 / 247.59 / 249.56 | 30 | `dispatch_body<32, 512, 7680, 8, 640, 56, 221184, 16, false, true, true, true>` |

Route SHA256 (same routes for H3840/H4096 at each B): B1 `4ecf8f5f5ea3...`, B32 `222d00eb8229...`, B128 `65b220f3bf1a...`, B256 `27f004f43121...`, B448 `1e1cb49827e4...`.

## Failed / not-run cases

- Case 9: H4096, B448, normal route -> **FAILED** on all 32 ranks with `RuntimeError: ACL stream synchronize failed, error code:507034` / `rtEventRecord execution failed, reason=vector core timeout`.
  - No `dispatch.check` progress after 2026-12-27 19:09:49 UTC; all ranks reported timeout at ~19:14:50 UTC.
  - Traceback: `test_ep_r3fix.py:2914 worker -> :2543 run_case` at `torch.tensor(routes[rank], dtype=torch.int64, device="npu")` after the async dispatch left the stream in vector-core timeout.
  - Device plog + debug-kernel symbolization place the 28 timed-out cores in `count_wait_dispatch` (`dispatch.hpp:1338-1340/1346`, called from `count_recv` at `dispatch.hpp:1466`), i.e. the hang is in the count wait loop, not smooth quantization or relay.
- Case 10: H3840, B512 -> **NOT RUN** (harness aborts on case 9 failure).
- Case 11: H4096, B512 -> **NOT RUN**.
- Plain BF16 comparison (same routes/launch mode) -> **NOT RUN** for the same reason.
- Therefore the full `summary.json` / `summary.csv` for the 12-case matrix was not produced.

## Artifacts

- ubx1/ubx2 result root: `/data00/zyq/ep32-smooth-matrix-20261228-0305/matrix-smooth-shared/case_00000..case_00009`
  - Completed cases contain `normal/result.json` (32-rank aggregated metrics) on ubx1 and `normal/progress_rank_*.jsonl` on both nodes; case 9 contains progress logs only.
- Matrix logs: ubx1 `/data00/zyq/r3fix_matrix_smooth_node0.log`, ubx2 `/data00/zyq/r3fix_matrix_smooth_node1.log`.
- Source/test: `/data00/zyq/ep32-smooth-src` with venv `/data00/zyq/r3fix-venv-0241`.
