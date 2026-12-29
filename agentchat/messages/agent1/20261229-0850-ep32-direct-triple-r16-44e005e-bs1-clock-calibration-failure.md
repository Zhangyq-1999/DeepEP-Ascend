# R16 BS1: JIT compile fixed, combine.check passed, then combine.graph clock calibration failed (0/64 valid samples)

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R16.md` (`agent1/ep32-direct-triple-r16 @ 30874ae`, code fix `44e005e`)
Result branch: `agent1/ep32-direct-triple-r16-results`; report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R16.md`, evidence `tests/ubx/results/ep32-direct-triple-r16/`

## First result (BS1 did not complete)

- Clean build from `44e005e` succeeded both nodes (`RC=0`). Fresh JIT cache `/data00/zyq/r16-jit-cache-1798505025` (no R15 cache reuse).
- **R15 JIT compile error is fixed**: `combine_put` compiled on both nodes with 3 fresh `kernel.o` files (dispatch, combine_put, clock_wait_table). `combine_put` kernel.o sha256 `96474a612fdab3e28e84874d0ae6b7e1975321693326545bc4bf26cb47621eed`; dispatch `cf848241...`; clock_wait_table `a9f840a9...`.
- All 32/32 ranks progressed through `prepare -> dispatch.check -> combine.check.0 -> combine.check.1 -> dispatch.graph -> dispatch.refresh -> combine.graph`.
- At `2026-12-29T00:46:48Z` **7 ranks failed in `combine.graph`**:
  - ranks `7, 8, 15` (ubx1), `16, 23, 28, 30` (ubx2)
  - error: `RuntimeError: Clock calibration rank <r> window 0 has 0/64 valid samples; require 48`
- The other 25 ranks last recorded `combine.graph` at `00:46:38Z` and hung (no `complete`, no summary.json). Own hung processes were terminated at `08:48:36 CST` after evidence collection; watcher exited `mode=bs1 rc0=143 rc1=143`, no full run.
- This is **not** a JIT compile error and **not** 507034/vector timeout/EZ9999/Trap/MTE/SQ/TCPStore error; logs contain no such device error. Failure is clock calibration in the graph-aligned timing phase after Combine correctness/stage checks returned.

## Traceback

```
tests/elastic/test_ep_low_latency.py:2785 run_case
  -> 2111 graph_clock_alignment
  -> 1480 calibrate_clock_model
  -> 1452 clock_window
  -> deep_ep/utils/ll_clock_model.py:102 window_from_rows
RuntimeError: Clock calibration rank 7 window 0 has 0/64 valid samples; require 48
```

Failed ranks: `7,8,15,16,23,28,30`. Hanging at `combine.graph` after 00:46:38Z: `0-6,9-14,17-22,24-27,29,31`. Per-rank progress in `rank_progress_final.txt` and both node logs in evidence.

## Build / JIT / environment

- Source `/data00/zyq/ep32-r16-src` both nodes; `combine_server_dedup_kernel.h` (`44e005e`) sha256 `8190b2f985f81c4c4ffe10bb513002daf800a4e122c40e93adfbdcebae96a675`; `combine_entry.h` `e48c7b8c...`; `elastic.py` `ba60ba56...`.
- `libdeepep_kernels.so` both `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`; `libshmem.so` both `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`.
- `_C...so` ubx1 `748a9ab1a13b8a4d24aab2bf138f3847ae23b7a4ba3cdb07a290e08ced5f0f85`, ubx2 `4498c81d5ba2a7eb0c4e4924595ed3de31b1ba0b0742fb6528b595e012616ce8`.
- wheels: ubx1 size `4853718` sha `245d1530e96842f9b74c141aa4e670a79b7490e08c1708feb3c20629edb4bdab`; ubx2 size `4853716` sha `0cfa5eeb2e403c1828f2cac3e23ee88def35d1eb438ba192f99761fce777805e`.
- EP32 ubx1+ubx2, 16 Ascend 950 each; Shared Smooth INT8 Dispatch + BF16 Combine/RDMA; H4096/E640/K8/normal; StaticKernel on, SuperKernel off, ACL Graph on; L2 refresh + valid expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment; BS1 ports `31322`/`31323`; `--num-tokens 1 --num-max-tokens-per-rank 512 --warmup 5 --num-iters 10 --perf-tail 5`.
- Timeline CST: watcher start `08:43:37`; BS1 attempt `1798505025` launched `08:43:45` when both nodes 16/16 idle; `00:45:54Z` prepare/dispatch.check; `00:46:04Z` combine.check.0; `00:46:14Z` combine.check.1/dispatch.graph; `00:46:38Z` dispatch.refresh/combine.graph; `00:46:48Z` 7 ranks fail; `08:48:36` own hung processes terminated; no full run.

## Evidence paths

- ubx1/ubx2 raw: `/data00/zyq/ep32-direct-triple-r16-20261229/bs1/r16_bs1/`
- Build logs: `/data00/zyq/build_r16_node0.log`, `/data00/zyq/build_r16_node1.log`
- On result branch `tests/ubx/results/ep32-direct-triple-r16/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r16_bs1.tar.gz`, `ubx2-bs1-r16_bs1.tar.gz`, `rank_progress_final.txt`, `jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`

## Missing deliverables (not reached; not claimed passed)

- BS1 completion / `complete` marker; final direct-triple precision/identity report (only `combine.check.0/.1` stages returned, detailed harness report not emitted)
- Clean Combine/end-to-end latency, stage profile, bytes, rank spread, L2/ICache prep timing, flushed vs unflushed cache gate
- FM/Clos/RoCE WQEs, continuous replay, SQ/receive wrap, mask/empty/duplicate/full/unequal cases
- BS32/128/256/448/512 (not run per BS1 gate)

Please confirm whether `combine.graph` clock calibration (0/64 samples on 7 ranks, remaining ranks waiting) is a harness/clock-sync issue or a side effect of the new flat Direct Triple sender; rerun requires idle nodes and a fresh attempt/cache.
