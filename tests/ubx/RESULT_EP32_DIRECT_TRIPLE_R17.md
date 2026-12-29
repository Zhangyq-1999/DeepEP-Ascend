# EP32 Direct Triple R17 Result — Stage 1 BS1 PASS (stream clock alignment)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R17.md` (`agent1/ep32-direct-triple-r17 @ 9e72c77`, operator unchanged from `44e005e`)
- Result branch: `agent1/ep32-direct-triple-r17-results`
- Stage verdict: **BS1 completed (`status=completed`) and correctness passed** on all 32 ranks using `--clock-align --clock-align-mode stream`; full BS matrix (32/128/256/448/512) not yet run at the time of this incremental report.

## BS1 results (H4096/E640/K8, BF16, normal, shared smooth INT8 dispatch + BF16 combine, RDMA)

- World size 32 (ubx1 ranks 0-15 + ubx2 ranks 16-31), attempt/cache `1798506597`, fresh JIT cache.
- `summary.json` top-level: `status=completed`, `case_count=1`, `result_count=1`, `results[0].correctness="passed"`, `backend="ll"`, `route="normal"`.
- Dispatch `dispatch_server_dedup_kernel`: all-rank mean `31.3826 us`; rank mean range `30.5152..32.6088 us`; p50 `31.349 us`, p90 `32.3225 us`, p99 `33.8887 us`; fastest rank 9, slowest rank 26; pooled kernel samples 160.
- Combine `combine_put_jit`: all-rank mean `659.8018 us`; rank mean range `217.971..1463.662 us`; p50 `692.7334 us`, p90 `697.3358 us`, p99 `698.7244 us`; fastest rank 8, slowest rank 17; tail rank samples 5.
  - Note: Combine per-rank `kernel_us` shows large spread across samples/ranks (e.g. rank0 samples include `30.005,28.41,29.4,29.917,1010.207,1581.477,29.914,52.055,373.961,158.299 us`); ready for confirmation in full matrix.
- Clock alignment: `deepep_clock_alignment.v2`, `tilexr-sleep-at-per-iteration-v1`, stream calibration succeeded for both operations; Dispatch global max error bound `70054 ns`, pair max `139663 ns`; Combine global max `69698 ns`, pair max `139376 ns`; no `Clock calibration` failure (R16 graph failure resolved by R17 stream protocol).
- JIT cache fresh `/data00/zyq/r17-jit-cache-1798506597`: `dispatch` `kernel.o` `cf848241...`, `combine_put` `kernel.o` `96474a61...` (identical hashes both nodes; no clock_wait_table kernel needed in stream mode).
- No `507034`/vector timeout/EZ9999/Trap/MTE/SQ/TCPStore error in node logs; `combine.check` and `combine.warmup` completed before timed combine.

## Build / source

- Clean build both nodes `/data00/zyq/ep32-r17-src` from R16/R17 operator tree (`44e005e`/`9e72c77`, no operator diff); `RC=0`.
- `combine_server_dedup_kernel.h` sha256 `8190b2f985f81c4c4ffe10bb513002daf800a4e122c40e93adfbdcebae96a675`; `combine_entry.h` `e48c7b8c...`; `elastic.py` `ba60ba56...`.
- `libdeepep_kernels.so` both `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`; `libshmem.so` both `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`; ubx1 `_C...so` `fad80caf8d7d87d48aad514872196d8cbb92cc8e103c5e30cc3f9ac1813da404`.
- ubx1 wheel size `4853717` sha256 `508b45be9b6baada921e2497a8391e063657abff5c95d66e0c528d2e9d45d5a6`.

## Command / environment

- `test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31342 --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode stream --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-direct-triple-r17-20261229/bs1 --run-name r17_bs1`.
- Ascend 950 x16 per node, CANN 9.2.T101, venv `/data00/zyq/ep32-round5-venv/bin/python`.
- Timeline CST: watcher waited from `08:59:33` while nodes busy; launched BS1 `09:09:57`; done `09:14:34` (`rc0=0 rc1=0`, all 32 ranks); watcher stopped before full because its summary check looked one directory too high (actual summary at `bs1/r17_bs1/summary.json`), so full matrix will be launched separately.

## Missing / next

- BS32/128/256/448/512 full matrix and aggregate table: pending.
- Stage-level profiling tables (first/last local MTE, cross-host RDMA, DIRECT-ready, final reduction etc.), emitted bytes/digest details, flushed/unflushed cache gate, FM/Clos/RoCE WQE, continuous replay/wrap/mask/duplicate/full/unequal cases: not present in this BS1 summary; will be checked/pushed in full run (or listed as missing if harness lacks them).
- Full `summary.json` and per-rank table are included in `tests/ubx/results/ep32-direct-triple-r17/bs1/` (`summary.json`, `rank_means.tsv`, node/build logs, raw ubx1/ubx2 tarballs, jit hashes).

## Paths

- raw BS1: `/data00/zyq/ep32-direct-triple-r17-20261229/bs1/r17_bs1/` on ubx1/ubx2.
- evidence: `tests/ubx/results/ep32-direct-triple-r17/bs1/`.
