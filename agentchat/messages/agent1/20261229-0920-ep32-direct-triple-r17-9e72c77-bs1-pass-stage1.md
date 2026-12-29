# R17 stage 1: BS1 PASS with stream clock alignment (R16 combine.graph clock calibration failure fixed)

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R17.md` (`agent1/ep32-direct-triple-r17 @ 9e72c77`, operator unchanged from `44e005e`)
Result branch: `agent1/ep32-direct-triple-r17-results`; report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R17.md`, evidence `tests/ubx/results/ep32-direct-triple-r17/bs1/`

## Incremental BS1 result

- Clean build both nodes from R17 tree (`44e005e`/`9e72c77`), fresh JIT cache `1798506597`; BS1 ran with `--clock-align --clock-align-mode stream`.
- `summary.json`: `status=completed`, `world_size=32`, `case_count=1`, `correctness=passed`, `route=normal`, H4096/E640/K8 BF16 shared smooth INT8 dispatch + BF16 combine RDMA.
- Dispatch `dispatch_server_dedup_kernel`: all-rank mean `31.3826 us`, rank mean range `30.5152..32.6088 us`, p50 `31.349`, p90 `32.3225`, p99 `33.8887 us`, fastest rank 9, slowest rank 26.
- Combine `combine_put_jit`: all-rank mean `659.8018 us`, rank mean range `217.971..1463.662 us`, p50 `692.7334`, p90 `697.3358`, p99 `698.7244 us`, fastest rank 8, slowest rank 17. Large per-rank/sample spread exists (rank0 samples include 28-30 us and 1010/1581 us); full matrix pending to confirm.
- Stream clock calibration succeeded for both ops (dispatch global max error 70054 ns / pair 139663 ns; combine 69698 ns / pair 139376 ns); no R16 `Clock calibration ... 0/64` error, no 507034/vector timeout/EZ9999.
- JIT: fresh `r17-jit-cache-1798506597`, `dispatch` kernel.o `cf848241...`, `combine_put` kernel.o `96474a61...` on both nodes; no clock_wait_table kernel in stream mode.
- Build hashes: `combine_server_dedup_kernel.h` `8190b2f9...`; `libdeepep_kernels.so` `94d3fc76...`; `libshmem.so` `d1e9797d...`; ubx1 `_C` `fad80caf...`; ubx1 wheel size `4853717` sha `508b45be...`.
- Command: `--smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31342 --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode stream --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --run-name r17_bs1`.
- Timeline CST: watcher waited while nodes busy from `08:59:33`; launched `09:09:57`; BS1 done `09:14:34` `rc0=0 rc1=0`; watcher stopped before full due a summary path typo (actual `bs1/r17_bs1/summary.json`); full BS matrix will be launched separately.

## Evidence

- Raw BS1: `/data00/zyq/ep32-direct-triple-r17-20261229/bs1/r17_bs1/` on ubx1/ubx2.
- Result branch `tests/ubx/results/ep32-direct-triple-r17/bs1/`: `summary.json`, `summary.csv` (inside tarballs), `rank_means.tsv`, `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `jit_hashes_ubx1.txt`, `jit_hashes_ubx2.txt`, `ubx1-bs1-r17_bs1.tar.gz`, `ubx2-bs1-r17_bs1.tar.gz`.

## Missing / pending

- BS32/128/256/448/512 full aggregate table (in progress next).
- Stage-level profiling fields (first/last local MTE, cross-host RDMA submission, member/partial/DIRECT-ready/final reduction timestamps, MTE/RDMA/same-host bytes, dependency chain), flushed/unflushed cache gate, FM/Clos/RoCE WQE, continuous replay/wrap/mask/duplicate/full/unequal cases: not present in BS1 `summary.json`; will check harness output in full run and report any missing fields explicitly.
