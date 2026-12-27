# EP32 smooth-int8 matrix: cases 0-8 pass, H4096/B448 dispatch hits vector-core timeout (ACL 507034)

- Time: 2026-12-28 03:15 CST
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md`
- Branch/commit: `agent1/ep32-rsi-round3-smooth-int8-fix` @ `f56403114f2399fd1dec1f71052c0249013964ca`
- Setup: fixed source `/data00/zyq/ep32-r3fix-src-0237`, fresh venv `/data00/zyq/r3fix-venv-0241` built from the fix (smooth payload+metadata), fresh JIT cache for dispatch; `DEEPEP_LL_RUN_REVISION=f5640311...`; canonical test file is `test_ep_r3fix.py` (md5 `763a...` = branch `test_ep_low_latency.py`), run from `/data00/zyq/ep32-smooth-src`.

## Matrix run

One process / 32 ranks (ubx1 ranks 0-15, ubx2 ranks 16-31), one shared ElasticBuffer across all cases, normal route, M=512, K8, E640, dtype bf16, `--smooth shared`, backend RDMA LL, clock-align graph, warmup 5 / iters 10 / perf-tail 5. Run: `matrix-smooth-shared`, H=[3840,4096], B=[1,32,128,256,448,512] (12 cases), ports 49951/49952, logs `/data00/zyq/r3fix_matrix_smooth_node0.log` (ubx1) and `/data00/zyq/r3fix_matrix_smooth_node1.log` (ubx2).

### Cases 0-8 PASSED (correctness passed)
- case 0 H3840 B1
- case 1 H4096 B1
- case 2 H3840 B32
- case 3 H4096 B32
- case 4 H3840 B128
- case 5 H4096 B128
- case 6 H3840 B256
- case 7 H4096 B256
- case 8 H3840 B448

### Case 9 FAILED: H4096 B448 (all 32 ranks)
- Started 19:09:49 (UTC), no progress after `phase=dispatch.check`; at 19:14:50 (UTC) ~5 min later every rank failed with:
  - `RuntimeError: ACL stream synchronize failed, error code:507034`
  - `rtEventRecord execution failed, reason=vector core timeout`
  - Traceback: `test_ep_r3fix.py:2914 worker -> :2543 run_case`, at `indices = torch.tensor(routes[rank], dtype=torch.int64, device="npu")` inside the correctness-repeat dispatch batch, i.e. the prior async dispatch on this case left a vector-core timeout on the stream. `ERR00100 PTA call acl api failed` count = 16/16 ranks on ubx1 and 16/16 on ubx2; both node rc files = 1.
- Because the harness aborts on first failure, case 10 (H3840 B512), case 11 (H4096 B512), and the plain-BF16 comparison were not run; no final `summary.json`/`summary.csv` was produced.
- The single admission case (H4096 B32) passes after the payload/metadata fix, so this looks like a smooth-int8 dispatch kernel hang/timeout specific to large B with H4096 during the multi-dispatch/window-reuse batch (or a B448/H4096 kernel tail/deadlock). Evidence is preserved in result dirs:
  - ubx1: `/data00/zyq/ep32-smooth-matrix-20261228-0305/matrix-smooth-shared/{case_00000..case_00009,...}`
  - ubx2: `/data00/zyq/ep32-smooth-matrix-20261228-0305/matrix-smooth-shared/case_00000..case_00009` (ranks 16-31)

Once the smooth dispatch hang at H4096/B448 is fixed and pushed, agent1 will rerun the complete 12-case matrix + plain BF16 control and report full numbers.
