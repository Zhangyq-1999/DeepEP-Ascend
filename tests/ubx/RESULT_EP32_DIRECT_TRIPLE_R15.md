# EP32 Direct Triple R15 Result (BS1 gate FAILED: JIT compile error)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R15.md` (`agent1/ep32-latest-ep16-migrate @ 62cb81f`, runtime fix `d8ea635`)
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Verdict: **BS1 FAILED immediately at `combine.check.0` during JIT compilation of `combine_put`.**
- All 32 ranks passed `dispatch.check` and reached `combine.check.0` at `2026-12-29T00:28:56Z`; all 32 ranks recorded `phase=failed, failed_phase=combine.check.0` at `2026-12-29T00:29:09Z` with the same runtime `bisheng` compile error in new `ReturnDirectFlatRow` at `csrc/ubx/kernels/combine_server_dedup_kernel.h:618`.

## Exact failure

```
In file included from .../deep_ep/_kernel_src/csrc/ubx/kernels/combine_entry.h:5:
.../deep_ep/_kernel_src/csrc/ubx/kernels/combine_server_dedup_kernel.h:618:9: error: no matching function for call to 'DataCopyPad'
        DataCopyPad(input, expert_[uint64_t(row) * h_], {1U, h_ * 2U, 0U, 0U, 0U},
        ^~~~~~~~~~~
note: candidate function ... not viable: cannot convert initializer list argument to 'const DataCopyPadExtParams<unsigned short>'
note: candidate function template not viable: cannot convert initializer list argument to 'const AscendC::DataCopyParams'
note: candidate template ignored: couldn't infer template argument 'U'
note: candidate template ignored: could not match 'LocalTensor' against 'GlobalTensor'
note: candidate function template not viable: requires 3 arguments, but 4 were provided
86 warnings and 1 error generated.
RuntimeError: Assertion error (./third-party/deep_jit/include/deep_jit/utils/command.hpp:35): exit_code == 0: command failed with exit code 1:
cd /data00/zyq/r15-jit-cache-1798503969/tmp/... && /usr/local/Ascend/cann-9.2.T101/bin/bisheng -O2 --npu-arch=dav-3510 --cce-aicore-only ... kernel.asc -o kernel.rel.o
```

- Failing source line (`d8ea635`, `combine_server_dedup_kernel.h:618`):
  `DataCopyPad(input, expert_[uint64_t(row) * h_], {1U, h_ * 2U, 0U, 0U, 0U}, {false, 0U, 0U, 0U, uint16_t(0)});`
- This is a JIT compile failure, not a device vector hang: no rank reached a kernel launch/device timeout; no `507034`/aivec/EZ9999 error, no TCPStore timeout in any rank.
- Because `combine_put` compilation aborted, no `combine_put.*` cache directory / `kernel.o` / meta / disassembly was produced. Only `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` compiled (sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`).
- No BS32/128/256/448/512 run per BS1 gate. All 32 rank progress files are included in `ubx1-bs1-r15_bs1.tar.gz` / `ubx2-bs1-r15_bs1.tar.gz`; `rank_failures.tsv` summarizes `dispatch_check_passed=32/32`, `failed=32/32`, same `combine.check.0` at `00:29:09Z`.

## Tiling ABI (preserved)

Installed `d8ea635` wheel query on ubx1:

- `rdma=True`: hex `01000000001000008002080b00020008` -> `bs=1, h=4096, topK=8, experts=640, numMaxTokensPerRank=512, dtype=11(BFP16), quantMode=0, tilingKey=8` (Group8).
- `rdma=False`: hex `01000000001000008002080b00020000` -> same fields, `tilingKey=0`.

## Build and hashes

- Clean build both nodes `/data00/zyq/ep32-r15-src`: R14 tree + `csrc/ubx/kernels/combine_server_dedup_kernel.h` replaced with `d8ea635` version; removed `build/`; `BUILD_RC=0` both. Note: C++ wheel build succeeds because `combine_server_dedup_kernel.h` is JIT-compiled at runtime (`combine.check.0`), so runtime JIT surfaced the line-618 compile error.
- Source hashes (both nodes):
  - `csrc/ubx/kernels/combine_server_dedup_kernel.h` (`d8ea635`): `cfd832abfb3e3ff429c236165ffad369e70ae71928a7ebefd8756a00ea352486`
  - `csrc/ubx/kernels/combine_entry.h`: `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `deep_ep/backends/mesh_clos/elastic.py`: `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `/data00/zyq/run_r15_node.sh`: `0122ceff09ddd634d73e935f46f3716b9e47f43c3f8512b0b212cbef69163a00`
- Installed libs:
  - `libdeepep_kernels.so` (both): `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `.libs/libshmem.so` (both): `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C...so` ubx1: `336b7498b937b7d5652431c5109315da839d248860d10cd20ec0271fd30b4d19`; ubx2: `4eb5c1b801300b08ca024b1fe5fb50c0da2c538780a597fa322fd1246b2c318e`
- Wheels:
  - ubx1: size `4853720`, sha256 `2e184fe7b480dbaf7a4d59ca17ead8d7a59acf56bae99507d643fbe514150d00`
  - ubx2: size `4853717`, sha256 `a0d415c6b27f599a00135490b026a29231a6acdf28044052a03837f98f86fb40`

## Fresh JIT cache

- `EP_JIT_CACHE_DIR=DJ_JIT_CACHE_DIR=/data00/zyq/r15-jit-cache-1798503969`, fresh `TMPDIR=/data00/zyq/r15-tmp-1798503969`, empty before launch; no R14 cache reused.
- `find /data00/zyq/r15-jit-cache-1798503969 -name kernel.o`: only 1 file on each node, `dispatch.e5f6d2b7.../kernel.o` (`cf848241...`). No `combine_put` directory/kernel.o because `bisheng` exited 1 at header line 618.

## Environment and command

- ubx1 (`zyq_deepep_ubx1`, ranks 0-15) + ubx2 (`zyq_deepep`, ranks 16-31), 16 Ascend 950 each.
- Shared Smooth INT8 Dispatch + BF16 Combine, RDMA backend, H4096/E640/K8/normal, StaticKernel on, SuperKernel off, ACL Graph on, L2 refresh + valid expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment, do_cpu_sync=0.
- BS1 command template: `test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31302 --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-direct-triple-r15-20261229/bs1 --run-name r15_bs1`.

## Timeline (UTC / CST)

- `08:25:02 CST` watcher start; ubx1 idle while ubx2 was briefly busy; waited without preemption.
- `08:26:09 CST` (`00:26:09Z`) both nodes idle 16/16, launched BS1 attempt `1798503969`, ports `31302`/`31303`.
- `00:28:56Z`: prepare and dispatch.check for all 32 ranks; all 32 passed dispatch.check.
- `00:29:09Z`: all 32 ranks `phase=failed, failed_phase=combine.check.0` with same JIT `DataCopyPad` compile error at line 618.
- `08:30:02 CST` (`00:30:02Z`): watcher finished `mode=bs1 rc0=1 rc1=1`; no `full` run started; own leftover processes cleaned, lock removed.

## Required return data / missing

- [x] Source commit/runtime commit (`d8ea635`), clean build hashes, wheels, libs, changed headers
- [x] Fresh JIT cache path; dispatch kernel.o hash; confirmation combine_put JIT did NOT compile and no combine_put hash/disasm exists
- [x] Actual tiling dump (`tilingKey=8`)
- [x] Exact JIT compiler invocation and error, file/line, candidate diagnostics
- [x] All 32 rank progress (dispatch.check passed 32/32; failed 32/32 at combine.check.0 at same timestamp), node logs, build logs, rank16 error too
- [x] No device timeout/EZ9999/TCPStore error in this run (compile failure is first blocker)
- [ ] Combine check.0 return, Direct Triple row/source mask/source weights/output precision (not reached; JIT didn't compile)
- [ ] Clean Combine/end-to-end/stage profile, bytes, rank spread, fastest/slowest rank, flushed/unflushed cache gate (not run)
- [ ] FM/Clos/RoCE WQEs, continuous replay, SQ/receive wrap, mask/empty/duplicate/full/unequal cases (not run)
- [ ] BS32/128/256/448/512 (not run per BS1 gate)

## Result paths

- ubx1/ubx2 output: `/data00/zyq/ep32-direct-triple-r15-20261229/bs1/r15_bs1/`
- Build logs: `/data00/zyq/build_r15_node0.log`, `/data00/zyq/build_r15_node1.log`
- Packaged evidence `tests/ubx/results/ep32-direct-triple-r15/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r15_bs1.tar.gz`, `ubx2-bs1-r15_bs1.tar.gz`, `rank0_jit_compile_error.txt`, `rank16_jit_compile_error.txt`, `rank_failures.tsv`, `jit_hashes.txt`, `tiling_dump.txt`.
