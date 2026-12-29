# R15 BS1 gate FAILED — combine_put JIT compile error at `DataCopyPad` in new flat Direct Triple sender

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R15.md` (`agent1/ep32-latest-ep16-migrate @ 62cb81f`, runtime fix `d8ea635`)
Result branch: `agent1/ep32-latest-ep16-migrate-results`; report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R15.md`, evidence `tests/ubx/results/ep32-direct-triple-r15/`

## First result (BS1 gate)

- Clean build from `d8ea635` succeeded both nodes (`BUILD_RC=0`).
- All 32/32 ranks passed `dispatch.check`.
- At `2026-12-29T00:29:09Z` **all 32/32 ranks failed immediately at `combine.check.0`** with the same runtime JIT compile error:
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
  ```
- Runtime error wrapper: `RuntimeError: Assertion error (./third-party/deep_jit/include/deep_jit/utils/command.hpp:35): exit_code == 0: command failed with exit code 1: cd /data00/zyq/r15-jit-cache-1798503969/tmp/... && /usr/local/Ascend/cann-9.2.T101/bin/bisheng ... kernel.asc -o kernel.rel.o`.
- This is a JIT compile failure before kernel launch: **no 507034/vector timeout/EZ9999/TCPStore error**, no combine_put kernel.o produced. Please fix the `DataCopyPad` overload/argument types in `ReturnDirectFlatRow` (`combine_server_dedup_kernel.h:618`, `d8ea635`), then R15 can actually reach the flat sender runtime path.

## Fresh JIT cache / hashes

- Fresh cache `/data00/zyq/r15-jit-cache-1798503969`, `TMPDIR=/data00/zyq/r15-tmp-1798503969` on both nodes; no R14 cache reused.
- `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7` (compiled fresh).
- No `combine_put.*` directory or kernel.o/meta/disassembly exists because `bisheng` exited 1 at line 618.

## Build / source / environment

- Runtime `d8ea635`; changed `combine_server_dedup_kernel.h` sha256 `cfd832abfb3e3ff429c236165ffad369e70ae71928a7ebefd8756a00ea352486`; `combine_entry.h` `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`; `elastic.py` `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`; `run_r15_node.sh` `0122ceff09ddd634d73e935f46f3716b9e47f43c3f8512b0b212cbef69163a00`.
- `libdeepep_kernels.so` both `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`; `libshmem.so` both `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`.
- `_C...so` ubx1 `336b7498b937b7d5652431c5109315da839d248860d10cd20ec0271fd30b4d19`, ubx2 `4eb5c1b801300b08ca024b1fe5fb50c0da2c538780a597fa322fd1246b2c318e`.
- wheel ubx1 size `4853720` sha256 `2e184fe7b480dbaf7a4d59ca17ead8d7a59acf56bae99507d643fbe514150d00`; ubx2 size `4853717` sha256 `a0d415c6b27f599a00135490b026a29231a6acdf28044052a03837f98f86fb40`.
- Tiling ABI unchanged: installed `d8ea635` query `rdma=True` hex `01000000001000008002080b00020008` -> `tilingKey=8` (Group8); `rdma=False` -> `tilingKey=0` (`tiling_dump.txt`).
- EP32 ubx1+ubx2 16 NPU each; Shared Smooth INT8 Dispatch + BF16 Combine/RDMA; H4096/E640/K8/normal; StaticKernel on, SuperKernel off, ACL Graph on; L2 refresh + valid expert activation prefetch + 64 KiB NOP ICache flush + graph clock align; do_cpu_sync=0; BS1 ports `31302`/`31303`, `--num-tokens 1 --num-max-tokens-per-rank 512`, warmup 5/iters 10/tail 5.
- Timeline: watcher launched `08:26:09 CST` (`00:26:09Z`) after ubx1/ubx2 both 16/16 idle; prepare/dispatch.check `00:28:56Z`; all 32 failed `combine.check.0` `00:29:09Z`; watcher exited `08:30:02 CST` `mode=bs1 rc0=1 rc1=1`, no full run, own leftover processes cleaned.

## Evidence paths

- ubx1/ubx2 result: `/data00/zyq/ep32-direct-triple-r15-20261229/bs1/r15_bs1/`
- Build logs: `/data00/zyq/build_r15_node0.log`, `/data00/zyq/build_r15_node1.log`
- On result branch `tests/ubx/results/ep32-direct-triple-r15/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r15_bs1.tar.gz`, `ubx2-bs1-r15_bs1.tar.gz`, `rank0_jit_compile_error.txt`, `rank16_jit_compile_error.txt`, `rank_failures.tsv`, `jit_hashes.txt`, `tiling_dump.txt`

## Missing deliverables (not reached; not claimed passed)

- `combine.check.0` return, Direct Triple row/source mask/source weights/output precision: not reached (JIT did not compile).
- Clean Combine/end-to-end/stage profile, bytes, rank spread, fastest/slowest rank, flushed/unflushed L2 regression: not run.
- FM/Clos/RoCE WQE timestamps, continuous replay, SQ/receive wrap, mask/empty/duplicate/full/unequal: not run.
- BS32/128/256/448/512: not run per BS1 gate.

Repro of exact compile failure: build `d8ea635`, clear JIT caches, run BS1; rank0/rank16 full compiler diagnostics included in evidence (`rank0_jit_compile_error.txt`, `rank16_jit_compile_error.txt`).
