# EP32 Direct Triple R16 Result (BS1: combine.check passed, then combine.graph clock calibration failure)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R16.md` (`agent1/ep32-direct-triple-r16 @ 30874ae`, code fix `44e005e`)
- Result branch: `agent1/ep32-direct-triple-r16-results`
- Verdict: **BS1 did not complete.** R16 fixed the R15 JIT compile error: `combine_put` compiled and `combine.check.0`/`combine.check.1` returned on all 32 ranks; however after `dispatch.graph` and `dispatch.refresh` passed, all ranks entered `combine.graph` at `2026-12-29T00:46:38Z` and 7 ranks failed at `2026-12-29T00:46:48Z` with `Clock calibration rank <r> window 0 has 0/64 valid samples; require 48`; the remaining 25 ranks hung in `combine.graph` (never reached `complete`). Processes were terminated as own hung teardown at `08:48:36 CST` after evidence collection.
- No `507034` / vector timeout / EZ9999 / Trap / MTE / SQ / TCPStore error was found in node logs for this run.

## Progress / failure evidence

- All 32 ranks progressed through:
  `prepare` -> `dispatch.check` -> `combine.check.0` -> `combine.check.1` -> `dispatch.graph` -> `dispatch.refresh` -> `combine.graph`.
- At `2026-12-29T00:46:48Z` exactly 7 ranks reported:
  `phase=failed, failed_phase=combine.graph, error="RuntimeError: Clock calibration rank <rank> window 0 has 0/64 valid samples; require 48"`:
  ranks `7, 8, 15` (ubx1) and `16, 23, 28, 30` (ubx2).
- Other 25 ranks (`0-6,9-14,17-22,24-27,29,31`) last progress entry is `combine.graph` at `00:46:38Z` with no later entry; they hung waiting in the calibration/collective path and did not write `complete` or summary.
- Python traceback locations:
  `tests/elastic/test_ep_low_latency.py:2785 run_case -> 2111 graph_clock_alignment -> 1480 calibrate_clock_model -> 1452 clock_window -> deep_ep/utils/ll_clock_model.py:102 window_from_rows`.
- All 32 rank progress files and both node logs are included in evidence; `rank_progress_final.txt` lists final state per rank.
- Both nodes were idle 16/16 at `08:43:45 CST` when BS1 launched (attempt `1798505025`); ubx2 had been busy before that and the watcher waited without preemption. Another task started occupying the nodes after our hang/cleanup, so no automatic retry was launched in this session.

## JIT compile result (R15 blocker fixed)

- Fresh cache `/data00/zyq/r16-jit-cache-1798505025`, `TMPDIR=/data00/zyq/r16-tmp-1798505025` on both nodes; empty before launch, no R15 cache reused.
- `combine_put` JIT compile **PASSED** on both nodes; 3 `kernel.o` files exist under fresh cache:
  - `cache/dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7` (`kernel.asc` `7321c30b6d4caee92c63e5d824b9ecee08dc5fcf54f81867fce2241f5c0cba86`)
  - `cache/combine_put.e0ea0c6d617e3cf10ad49266f3f97c74/kernel.o` sha256 `96474a612fdab3e28e84874d0ae6b7e1975321693326545bc4bf26cb47621eed` (`kernel.asc` `a68b30faee6d7f0c0f5db55ce0ffa3611f4694fd014e19b60b8c930220c7d394`)
  - `cache/clock_wait_table.563a96ad40b6882a2c84a26b383ebab2/kernel.o` sha256 `a9f840a971f333231bb9101c940dda3acb1ced58eeb00232b89a80bc1ddb4398` (`kernel.asc` `7fad1599ce5a8fed2082d4d1d18d0cabb1d025a11112e0970747818ca41f5270`)
- Identical hashes on ubx1 and ubx2 (`jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`).

## Build and hashes

- Source tree `/data00/zyq/ep32-r16-src` on both nodes: R15 source tree with `csrc/ubx/kernels/combine_server_dedup_kernel.h` from `44e005e`; removed `build/` and reinstalled with venv `/data00/zyq/ep32-round5-venv/bin/python`; `RC=0` both.
- Source hashes (both nodes):
  - `csrc/ubx/kernels/combine_server_dedup_kernel.h` (`44e005e`): `8190b2f985f81c4c4ffe10bb513002daf800a4e122c40e93adfbdcebae96a675`
  - `csrc/ubx/kernels/combine_entry.h`: `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `deep_ep/backends/mesh_clos/elastic.py`: `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `/data00/zyq/run_r16_node.sh` (content in log/message; revision `44e005e`)
- Installed libs:
  - `libdeepep_kernels.so` both: `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `.libs/libshmem.so` both: `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C...so` ubx1: `748a9ab1a13b8a4d24aab2bf138f3847ae23b7a4ba3cdb07a290e08ced5f0f85`; ubx2: `4498c81d5ba2a7eb0c4e4924595ed3de31b1ba0b0742fb6528b595e012616ce8`
- Wheels:
  - ubx1: size `4853718`, sha256 `245d1530e96842f9b74c141aa4e670a79b7490e08c1708feb3c20629edb4bdab`
  - ubx2: size `4853716`, sha256 `0cfa5eeb2e403c1828f2cac3e23ee88def35d1eb438ba192f99761fce777805e`

## Environment and command

- ubx1 (`zyq_deepep_ubx1`, ranks 0-15) + ubx2 (`zyq_deepep`, ranks 16-31), 16 Ascend 950 each.
- Shared Smooth INT8 Dispatch + BF16 Combine/RDMA; H4096/E640/K8/normal; StaticKernel on, SuperKernel off, ACL Graph on; L2 refresh + valid expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment.
- BS1 command: `test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31322 --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-direct-triple-r16-20261229/bs1 --run-name r16_bs1`.
- Timeline CST: watcher start `08:43:37`; launch BS1 attempt `1798505025` `08:43:45`; prepare/dispatch.check `00:45:54Z`; combine.check.0 `00:46:04Z`; combine.check.1 `00:46:14Z`; dispatch.graph `00:46:14Z`; dispatch.refresh/combine.graph `00:46:38Z`; failures `00:46:48Z`; own hung processes terminated `08:48:36`; watcher out `mode=bs1 rc0=143 rc1=143`, no full run.

## Required return data / missing

- [x] Source commit/protocol/branch, clean build hashes, wheel/libs/_C hashes, fresh JIT cache hashes incl. `combine_put` JIT pass
- [x] Per-rank progress for all 32 ranks and exact error/traceback for failed ranks; full node/build logs; rank progress summary
- [x] `dispatch.check`, `combine.check.0`, `combine.check.1` stage completions recorded on all 32 ranks
- [ ] Overall BS1 completion / `complete` marker: not reached due `combine.graph` clock calibration failure/hang
- [ ] Direct Triple row/source mask/source weights/output precision detailed assertions: harness did not emit separate report; only check stages `.0/.1` returned before failure, later check in combine graph not reached
- [ ] Clean Combine/end-to-end latency, stage profile, bytes, rank spread, L2/ICache preparation timing, flushed vs unflushed cache gate: not run (BS1 did not complete)
- [ ] FM/Clos/RoCE WQE timestamps, continuous replay, SQ/receive wrap, mask/empty/duplicate/full/unequal cases: not run
- [ ] BS32/128/256/448/512: not run per BS1 gate

## Result paths

- ubx1/ubx2 raw result: `/data00/zyq/ep32-direct-triple-r16-20261229/bs1/r16_bs1/`
- Build logs: `/data00/zyq/build_r16_node0.log`, `/data00/zyq/build_r16_node1.log`
- Packaged evidence `tests/ubx/results/ep32-direct-triple-r16/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r16_bs1.tar.gz`, `ubx2-bs1-r16_bs1.tar.gz`, `rank_progress_final.txt`, `jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`
