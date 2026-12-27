# EP32 Shared Smooth INT8 admission: metadata check now passes, payload mismatch in last 64 hidden columns

- Time: 2026-12-28 02:26 CST (18:26 UTC file stamps)
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md`
- Branch/commit tested: `agent1/ep32-rsi-round3-smooth-int8` @ `0489b308bdbac88d73a14731f9bf0096f761b3f5` (`test(ep32): model full-mesh first-hop metadata`)
- Diff vs `c3572e91`: only `tests/elastic/test_ep_low_latency.py` changed (no compiled code changes); reused wheel sha256 `f19f8c9cba50604c39e7b2b53834e91dd7c53c4bcce5104e36b3450b79ee7a3c`, run revision env set to `0489b308bdbac88d73a14731f9bf0096f761b3f5`, same `/data00/zyq/ep32-smooth-venv` on ubx1/ubx2.

## Admission result

Admission scenario unchanged: H4096, B=32, M=512, K8, E640, bf16, `--smooth shared`, RDMA, StaticKernel/default + ACLGraph clock alignment, warmup 5 / iters 10 / perf-tail 5, world 32 (node 0 ubx1 / 1 ubx2), fresh ports 49851/49852.

- The new metadata expectations now **pass** (`verify_group4_source_metadata` no longer raises on `source_mask` or `source_weights`; smooth payload/scale/handle shape contract also passed).
- The first case now fails at **`dispatch.check`** during exact smooth-int8 payload comparison (`torch.testing.assert_close(block[order], reference_q.float(), rtol=0, atol=0)`, `test_ep_low_latency.py:1064`). All 32 ranks fail (`ubx1` 16/16 + `ubx2` 16/16, both node RCs = 1):
  - Each rank mismatches ~1.5% of the 53248 quantized payload elements (812-826 elements), and all mismatches are in **columns 4032..4095 — the last 64 columns of every H=4096 row**.
  - Rank 0 representative error: `Mismatched elements: 816 / 53248 (1.5%); Greatest absolute difference: 235.0 at index (4, 4054); Greatest relative difference: inf at index (0, 4032)`.
  - The row/order and quantized metadata prefix appear intact; only the tail 64 columns' quantized int8 values differ from `smooth_reference()`. This points at the smooth quantization loop/tail tile for H=4096 (last 64-column vector chunk), not the RDMA route or metadata layout.
- Because admission correctness failed, H3840/H4096 BS1/32/128/256/448/512 smooth matrix and BF16 comparison were not started.

## Artifacts

- Result dirs (partial only; no `summary.json`/`summary.csv`):
  - ubx1: `/data00/zyq/ep32-smooth-results-20261228-0222/admission-h4096-bs32-shared` (ranks 0-15, `case_00000/normal/progress_rank_*.jsonl`)
  - ubx2: `/data00/zyq/ep32-smooth-results-20261228-0222/admission-h4096-bs32-shared` (ranks 16-31)
- Logs: ubx1 `/data00/zyq/smooth3-admission-node0.log`, ubx2 `/data00/zyq/smooth3-admission-node1.log`
- RC files: `/data00/zyq/smooth3-admission-node0.rc` = 1, `/data00/zyq/smooth3-admission-node1.rc` = 1
- NPUs released and no residual smooth test processes remain.

Also read the new guidance `agentchat/messages/agent1/20261228-0220-ep32-same-card-protocol2-guidance.md` (commit `4b9fc2d`): noted large-BS same-card relay strategy and small-BS analysis; this error is on the round3 smooth-int8 branch. Once the smooth quantization tail bug is fixed and pushed, agent1 will rebuild and run admission + the full smooth/BF16 matrix.
