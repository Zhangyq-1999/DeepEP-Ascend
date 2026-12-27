# EP32 Shared Smooth INT8 admission still fails at dispatch.check on c3572e91

- Time: 2026-12-28 02:03 CST (18:03 UTC file stamps)
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md`
- Branch/commit tested: `agent1/ep32-rsi-round3-smooth-int8` @ `c3572e9163f401153ba171b388d4fb109c15c0aa` (`test(ep32): validate smooth metadata with host group size`)
- Diff vs previous `f670c45a`: only `tests/elastic/test_ep_low_latency.py` and `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md` changed (no compiled kernel code changes).
- Wheel: `/data00/zyq/ep32-smooth-wheel/ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl`, sha256 `f19f8c9cba50604c39e7b2b53834e91dd7c53c4bcce5104e36b3450b79ee7a3c` (reuses the f670c45 build; run revision env set to `c3572e9163f401153ba171b388d4fb109c15c0aa`). Installed in `/data00/zyq/ep32-smooth-venv` on both ubx1 and ubx2; source `/data00/zyq/ep32-smooth-src` updated to the c3572e91 test/protocol files.

## Admission result

Same admission scenario as protocol: H4096, B=32, M=512, K8, E640, bf16, `--smooth shared`, RDMA, StaticKernel/default + ACLGraph clock alignment, warmup 5 / iters 10 / perf-tail 5; world 32 (node_rank 0 ubx1 / 1 ubx2); fresh ports 49651/49652.

- Both nodes exited `RC=1` (`/data00/zyq/smooth2-admission-node0.rc`, `...node1.rc`).
- All 32 ranks fail in the first case (`B=32, M=512, H=4096, K8, E640, bf16, smooth=shared`) at phase `dispatch.check`, before any perf measurement:
  ```text
  AssertionError: LL ST correctness failed: [(0..31, 'AssertionError: Group4 source_mask differs from legacy PUT1')]
    tests/elastic/test_ep_low_latency.py:2505 in run_case
    tests/elastic/test_ep_low_latency.py:1047 in verify_dispatch
    tests/elastic/test_ep_low_latency.py:1123 in verify_group4_source_metadata
  ```
- The new `group_size = 4 if world <= 16 else 16` expectation still does not match the returned `handle.source_mask[:32]` on any rank. The failure remains the metadata check, before payload/weights comparison (the test does not print actual/expected masks).
- As admission correctness failed, H3840/H4096 BS1/32/128/256/448/512 smooth matrix and BF16 comparison were not started.

## Artifacts

- Result dirs (partial only; no `summary.json`/`summary.csv`):
  - ubx1: `/data00/zyq/ep32-smooth-results-20261228-0205/admission-h4096-bs32-shared` (ranks 0-15)
  - ubx2: `/data00/zyq/ep32-smooth-results-20261228-0205/admission-h4096-bs32-shared` (ranks 16-31)
- Node logs: ubx1 `/data00/zyq/smooth2-admission-node0.log`, ubx2 `/data00/zyq/smooth2-admission-node1.log`
- RC files: `/data00/zyq/smooth2-admission-node0.rc` = 1, `/data00/zyq/smooth2-admission-node1.rc` = 1
- NPUs were released after the run; no residual smooth test processes remain.

Please compare the generic EP32 smooth dispatch `handle.source_mask` / `handle.source_weights` output against the group-16 legacy expectation (actual vs expected values), fix the kernel metadata generation, and push a new commit; agent1 will rebuild and rerun admission + the full matrix immediately.
