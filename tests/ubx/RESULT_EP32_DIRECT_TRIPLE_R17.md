# EP32 Direct Triple R17 Result — Stage 1 BS1 PASS (stream clock alignment)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R17.md` (`agent1/ep32-direct-triple-r17 @ 9e72c77`, operator unchanged from `44e005e`)
- Result branch: `agent1/ep32-direct-triple-r17-results`
- Stage verdict (updated after stage 2): **BS1 and full BS matrix (1/32/128/256/448/512) both ran to `status=completed` with `correctness=passed` on all 32 ranks** using `--clock-align --clock-align-mode stream`; however **clock-alignment release lateness and kernel timings show a severe multi-second anomaly at several BS values** (see Stage 2 anomaly section), so these latencies are not trustworthy as clean kernel performance.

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

---

# Stage 2 (incremental): Full BS matrix completed — correctness passed, severe clock-alignment/timing anomaly

- Run: attempt `1798507720`, fresh cache `/data00/zyq/r17-jit-cache-1798507720`, ports `31352`/`31353`; launched `09:28:40 CST`, finished `09:49:44 CST`, `rc0=0 rc1=0`, all 6 cases `complete`, `summary.json status=completed`, `world_size=32`, `case_count=6`, `result_count=6`.
- Source `44e005e`/`9e72c77`; clean build both nodes; `combine_server_dedup_kernel.h` `8190b2f9...`; `libdeepep_kernels.so` `94d3fc76...`; `libshmem.so` `d1e9797d...`; ubx1 `_C` `fad80caf...`; ubx1 wheel `508b45be...`.
- Full-run JIT cache has 4 kernel.o (2 combine_put variants + dispatch) on both nodes: dispatch `cf848241...`; combine_put `e0ea0c6d.../kernel.o` `96474a61...`; combine_put `2b4b2608.../kernel.o` `8fbca679...`; combine_put `ade3848d.../kernel.o` `0f8ff6be...`; no clock_wait_table kernel. Identical both nodes (`jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`).

## Aggregate results (kernel_us from summary.json; all `correctness=passed`)

| BS | op | all-rank mean | p50 | p90 | p99 | min rank mean | median rank mean | max rank mean | spread | fastest | slowest |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | dispatch | 31.2660 | 31.1680 | 32.0893 | 32.8623 | 30.2580 | 31.2735 | 31.9206 | 1.6626 | 28 | 31 |
| 1 | combine | 712.1807 | 709.8802 | 809.6876 | 860.3292 | 39.8750 | 409.3788 | 2002.0154 | 1962.1404 | 26 | 16 |
| 32 | dispatch | 65.4371 | 65.3075 | 68.4305 | 71.0289 | 61.3172 | 65.2740 | 69.4218 | 8.1046 | 15 | 18 |
| 32 | combine | 1587.1698 | 1561.0433 | 1640.0810 | 1646.7820 | 682.6364 | 1621.0272 | 1802.7402 | 1120.1038 | 26 | 22 |
| 128 | dispatch | 7570160.7385 | 8590225.2515 | 8590263.0425 | 8590289.2783 | 6872201.8968 | 6872221.8291 | 8590248.7996 | 1718046.9028 | 15 | 19 |
| 128 | combine | 1317.3652 | 1023.6179 | 1877.6112 | 1995.9335 | 923.6764 | 1353.1766 | 1621.9424 | 698.2660 | 12 | 22 |
| 256 | dispatch | 8590457.6227 | 8590456.8865 | 8590474.5558 | 8590487.9578 | 8590446.8068 | 8590455.0927 | 8590469.9852 | 23.1784 | 8 | 0 |
| 256 | combine | 1719526.5339 | 2104.1068 | 5155092.7654 | 8246755.9869 | 1718458.4694 | 1719601.0341 | 1719905.8144 | 1447.3450 | 26 | 22 |
| 448 | dispatch | 8590617.0103 | 8590616.9015 | 8590628.1776 | 8590637.8270 | 8590608.0528 | 8590616.1820 | 8590627.7002 | 19.6474 | 8 | 16 |
| 448 | combine | 1667.8203 | 1778.8550 | 1866.4704 | 1887.5214 | 1207.8672 | 1671.7312 | 1932.7252 | 724.8580 | 26 | 20 |
| 512 | dispatch | 17180657.7080 | 17180654.7425 | 17180688.8615 | 17180709.3777 | 17180639.5650 | 17180654.4167 | 17180680.3130 | 40.7480 | 12 | 1 |
| 512 | combine | 8590680.1268 | 8590642.4344 | 8590796.0808 | 8590819.0663 | 8589971.3886 | 8590705.4524 | 8590890.3374 | 918.9488 | 26 | 6 |

- Normal fast values: Dispatch BS1 `31.27 us`, BS32 `65.44 us`; Combine BS32 `1587 us`, BS128 `1317 us`, BS448 `1668 us`.
- **Severe anomaly**: Dispatch BS128 `~7.57 s`, BS256 `~8.59 s`, BS448 `~8.59 s`, BS512 `~17.18 s`; Combine BS256 `~1.72 s`, BS512 `~8.59 s`, and virtually all Combine cases have extreme rank spread (`BS1 39.9..2002 us`, `BS32 683..1803 us`) and raw samples with isolated 1000-2800 us values among 28-30 us samples. Values like `8590xxx us` are repeated across ranks/cases.

## Clock alignment records (stream)

- `schema=deepep_clock_alignment.v2`, `model_schema=deepep_clock_model.v3`, `accuracy_status=reported_only`, `residual_validated=True`, `rate_resolved=True`, `rate_ppm=0.0` for all 12 op/case entries; 64 samples, 3 calibration windows, `lead_us=2000000`, `interval_us=1000`.
- Clock model error stays small: global max error `69367..71278 ns`, pair error bound max `138322..141672 ns`, max model error bound `12353..12959 ns`.
- **But release lateness is huge at several cases** (`release_lateness_max_ns`): Dispatch BS1/BS32 `9 ns`, BS128 `34357129021.5 ns` (~34.36 s), BS256 `38652635553 ns` (~38.65 s), BS448 `47243350546.5 ns` (~47.24 s), BS512 `77308569901 ns` (~77.31 s). Combine BS1 `30.36 s`, BS32 `27.82 s`, BS128 `8.62 s`, BS256 `8.62 s`, BS448 `30.17 s`, BS512 `60.16 s`. This correlates with the multi-second kernel timings and indicates the `tilexr-sleep-at-per-iteration-v1` / stream alignment scheduling did not preserve the intended ~1 ms iteration cadence for these cases. No device timeout/507034/EZ9999 was logged; correctness still passed.

## Required return data / missing in Stage 2

- [x] All 6 BS values (1/32/128/256/448/512), per-rank kernel_us/mean/median/min/max, all-rank mean, p50/p90/p99, fastest/slowest rank and spread (`matrix_aggregate.tsv`, `rank_means.tsv`, `summary.json`, `summary.csv`, `ranks.csv`, `cases.json`)
- [x] Per-rank progress/result JSON and both node/build logs (small tar); full raw 11 GB profiler trees remain on nodes (`/data00/zyq/ep32-direct-triple-r17-20261229/full/r17_full/`) and are not pushed due size
- [x] Clock alignment records extracted (`clock_alignment_summary.tsv`, full models inside `summary.json`)
- [x] JIT hashes for all compiled kernels both nodes
- [ ] End-to-end latency separate from kernel time: `summary.json` only exposes kernel_us; no separate end-to-end field
- [ ] Stage-level timestamps: first/last local MTE submission, first/last cross-host RDMA submission, local member completion, partial subtotal completion, DIRECT-ready, first/last final reduction token, final output completion, last finishing core/dependency chain: not emitted by this harness summary
- [ ] Transfer byte counters: local MTE bytes, cross-host RDMA bytes, same-host RDMA bytes (cannot assert same-host=0 from this summary); no byte/digest comparison report in summary beyond `comparison.output_digest_sha256`
- [ ] Cache preparation time separated from Combine kernel time, flushed vs unflushed control/L2 regression gate: R17 summary does not expose separate cache prep/control fields
- [ ] FM/Clos/RoCE WQE submit/arrival timestamps, continuous multi-round replay, SQ/receive wrap, mask/empty/route duplicate/full/unequal cases: not present in this run (`route=normal`, one case per BS)
- [ ] Detailed direct-triple precision/row/mask/source weights assertions outside `correctness=passed`: not separately itemized in summary

## Stage 2 paths

- Raw full result: `/data00/zyq/ep32-direct-triple-r17-20261229/full/r17_full/` (11G ubx1 / 9.9G ubx2).
- Pushed small evidence `tests/ubx/results/ep32-direct-triple-r17/full/`: `summary.json`, `matrix_aggregate.tsv`, `rank_means.tsv`, `clock_alignment_summary.tsv`, `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`, `ubx1-full-small.tar.gz`, `ubx2-full-small.tar.gz`.
