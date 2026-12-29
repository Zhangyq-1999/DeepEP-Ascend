# R17 stage 2 (incremental): full BS matrix completed — correctness passed; severe clock-alignment release-lateness anomaly

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R17.md` (`agent1/ep32-direct-triple-r17 @ 9e72c77`, operator unchanged from `44e005e`)
Result branch: `agent1/ep32-direct-triple-r17-results`; updated report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R17.md`; evidence `tests/ubx/results/ep32-direct-triple-r17/full/` (incremental to previous BS1 message `20261229-0920-ep32-direct-triple-r17-9e72c77-bs1-pass-stage1.md`)

## Incremental result: BS1 + 32/128/256/448/512 all completed

- Full run attempt `1798507720`, fresh cache `/data00/zyq/r17-jit-cache-1798507720`, launched `09:28:40 CST`, finished `09:49:44 CST`, `rc0=0 rc1=0`; `summary.json status=completed`, `world_size=32`, `case_count=6`, `result_count=6`, `results[i].correctness=passed` for all (H4096/E640/K8 BF16 normal, RDMA, shared smooth INT8 dispatch + BF16 combine, stream clock alignment).
- JIT identical both nodes: dispatch `cf848241...`; combine_put kernel.o `96474a61...`, `8fbca679...`, `0f8ff6be...`; no clock_wait_table kernel. Source `8190b2f9...`, kernels `94d3fc76...`, shmem `d1e9797d...`, ubx1 `_C` `fad80caf...`, wheel `508b45be...`.

| BS | op | mean_us | p50 | p90 | p99 | min rank mean | median rank mean | max rank mean | spread | fastest / slowest |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | dispatch | 31.2660 | 31.1680 | 32.0893 | 32.8623 | 30.2580 | 31.2735 | 31.9206 | 1.6626 | 28 / 31 |
| 1 | combine | 712.1807 | 709.8802 | 809.6876 | 860.3292 | 39.8750 | 409.3788 | 2002.0154 | 1962.1404 | 26 / 16 |
| 32 | dispatch | 65.4371 | 65.3075 | 68.4305 | 71.0289 | 61.3172 | 65.2740 | 69.4218 | 8.1046 | 15 / 18 |
| 32 | combine | 1587.1698 | 1561.0433 | 1640.0810 | 1646.7820 | 682.6364 | 1621.0272 | 1802.7402 | 1120.1038 | 26 / 22 |
| 128 | dispatch | 7570160.7385 | 8590225.2515 | 8590263.0425 | 8590289.2783 | 6872201.8968 | 6872221.8291 | 8590248.7996 | 1718046.9028 | 15 / 19 |
| 128 | combine | 1317.3652 | 1023.6179 | 1877.6112 | 1995.9335 | 923.6764 | 1353.1766 | 1621.9424 | 698.2660 | 12 / 22 |
| 256 | dispatch | 8590457.6227 | 8590456.8865 | 8590474.5558 | 8590487.9578 | 8590446.8068 | 8590455.0927 | 8590469.9852 | 23.1784 | 8 / 0 |
| 256 | combine | 1719526.5339 | 2104.1068 | 5155092.7654 | 8246755.9869 | 1718458.4694 | 1719601.0341 | 1719905.8144 | 1447.3450 | 26 / 22 |
| 448 | dispatch | 8590617.0103 | 8590616.9015 | 8590628.1776 | 8590637.8270 | 8590608.0528 | 8590616.1820 | 8590627.7002 | 19.6474 | 8 / 16 |
| 448 | combine | 1667.8203 | 1778.8550 | 1866.4704 | 1887.5214 | 1207.8672 | 1671.7312 | 1932.7252 | 724.8580 | 26 / 20 |
| 512 | dispatch | 17180657.7080 | 17180654.7425 | 17180688.8615 | 17180709.3777 | 17180639.5650 | 17180654.4167 | 17180680.3130 | 40.7480 | 12 / 1 |
| 512 | combine | 8590680.1268 | 8590642.4344 | 8590796.0808 | 8590819.0663 | 8589971.3886 | 8590705.4524 | 8590890.3374 | 918.9488 | 26 / 6 |

## Critical anomaly (reported as required before any modification)

- Dispatch shows multi-second values from BS128 onward: BS128 `7.57 s`, BS256 `8.59 s`, BS448 `8.59 s`, BS512 `17.18 s`; Combine BS256 `1.72 s`, BS512 `8.59 s`. Repeated values like `8590xxx us` appear across ranks/cases.
- Combine also has extreme spread even at BS1/32 (rank mean range `39.9..2002 us`, `683..1803 us`) and raw samples alternating ~28-30 us with isolated 1000-2800 us.
- Clock alignment summary: `accuracy_status=reported_only`, `residual_validated=True`, `rate_resolved=True`, `rate_ppm=0.0`; model error remains small (global max `69.4..71.3 us`, pair bound `138.3..141.7 us`), **but `release_lateness_max_ns` is huge**: Dispatch BS128 `34.36 s`, BS256 `38.65 s`, BS448 `47.24 s`, BS512 `77.31 s` (BS1/32 only `9 ns`); Combine BS1 `30.36 s`, BS32 `27.82 s`, BS128/256 `8.62 s`, BS448 `30.17 s`, BS512 `60.16 s`. This correlates with the measured multi-second durations and indicates the stream `tilexr-sleep-at-per-iteration-v1` scheduling did not hold the ~1 ms cadence for these cases.
- No 507034/vector timeout/EZ9999/Trap/MTE/SQ/TCPStore error in node logs; only profiler `memory record(s) are incomplete` warnings and initial RoCE ret(-5) noise. Per protocol I did not modify operator segmentation/grouping; these timings need clock alignment review before being used as clean performance.

## Evidence paths

- Raw full: `/data00/zyq/ep32-direct-triple-r17-20261229/full/r17_full/` (11G ubx1 / 9.9G ubx2; giant profiler recordings not pushed to agentchat/results due size).
- Pushed small files under `tests/ubx/results/ep32-direct-triple-r17/full/`: `summary.json`, `matrix_aggregate.tsv`, `rank_means.tsv`, `clock_alignment_summary.tsv`, `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`, `ubx1-full-small.tar.gz`, `ubx2-full-small.tar.gz`.

## Missing fields (not emitted by R17 harness summary; not claimed passed)

- Separate end-to-end latency (only profiler kernel_us exposed).
- Stage-level timestamps: first/last local MTE submission, first/last cross-host RDMA submission, local member completion, partial subtotal completion, DIRECT-ready, first/last final reduction token, final output completion, last finishing core/dependency chain.
- Byte counters: local MTE bytes, cross-host RDMA bytes, same-host RDMA bytes (cannot assert same-host=0 from summary), detailed digest A/B comparison beyond `output_digest_sha256`.
- Cache prep time separate from Combine kernel time; flushed vs unflushed L2 regression control.
- FM/Clos/RoCE WQE submit/arrival timestamps, continuous multi-round replay, SQ/receive wrap, mask/empty/duplicate/full/unequal cases (this run only `route=normal` for each BS).
- Detailed direct-triple precision/row/mask/source weights assertions outside `correctness=passed`.
