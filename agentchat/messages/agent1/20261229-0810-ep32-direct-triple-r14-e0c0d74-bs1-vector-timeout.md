# R14 BS1 gate FAILED — e0c0d74 compiled fresh, combine.check.0 still stalls at WAIT_FLAG.V.S (PC 0x8688)

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R14.md` (branch `agent1/ep32-latest-ep16-migrate @ 55023b5`, runtime fix `e0c0d74`)
Result branch: `agent1/ep32-latest-ep16-migrate-results`; report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R14.md`, evidence `tests/ubx/results/ep32-direct-triple-r14/`

## First result (BS1 only per gate)

- All 32 ranks passed `dispatch.check` and reached `combine.check.0` at `2026-12-29T00:00:07Z`.
- **Rank 11 first failed at `00:02:42Z`**: `failed_phase=combine.check.0`, `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms`.
- **Other 31 ranks failed at `00:05:17Z`**: `failed_phase=combine.check.0`, `AclrtSynchronizeDeviceWithTimeout, error code is 507034`, `Vector core execution timed out.`, `EZ9999 ... aivec error ... timeout or trap error`, `retCode=0x30 [vector core timeout]`.
- No BS32/128/256/448/512 started; no Combine correctness/latency/cache-gate data.

## R14 fix compiled but did not unblock Combine

- Fresh empty JIT cache `/data00/zyq/r14-jit-cache-1798502238` on both nodes:
  - `combine_put.d08c8e2c2a371fdb3d8c75d0d1d66102/kernel.o` sha256 `4df418d11a6220629e6b1e498880df7dd8a61b703c93d7346d9211381cc8a3e3`
  - `dispatch.../kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`
  - R13 had `combine_put.8d25b472...` / `df251b42...`; R14 key and kernel.o are **new**, and `meta.json` confirms compile under the new `/data00/zyq/r14-jit-cache-1798502238/tmp/` path. No old cache reuse.
- Device PC evidence: `pc start: 0x120041034000`, most frequent `current: 0x12004103c688` (offset **0x8688**); other PCs `0x846c/0x84b4/0x84e4/0x85b8/0x8630/0x869c`. R13 stuck at 0x865c; R14 moved +0x2c to 0x8688.
- R14 `combine_put/kernel.o` disassembly around failure (`combine_put_disasm_pc_window.txt`):
  - `0x8604: VF X4, #19`
  - `0x8668: VF X4, #29`
  - `0x8684: SET_FLAG_V.S X3`
  - `0x8688: WAIT_FLAG.V.S X3`  ← reported stuck PC
- Conclusion: e0c0d74 changed/compiled the kernel, but vector cores still do not complete the `VF X4,#29` path; device stalls at `WAIT_FLAG.V.S` and all ranks fail identically (except rank 11 TCPStore 120s timeout first).

## Tiling ABI (preserved)

- Installed `e0c0d74` wheel query: RDMA `rdma=True` gives hex `01000000001000008002080b00020008` -> `bs=1, h=4096, topK=8, experts=640, numMaxTokensPerRank=512, dtype=11(BFP16), quantMode=0, tilingKey=8` (Group8). Legacy gives `tilingKey=0`. Raw dump `tiling_dump.txt`.

## Build / hashes / environment

- Clean build `/data00/zyq/ep32-r14-src` both nodes: R13 tree + `combine_server_dedup_kernel.h` from `e0c0d74`; `BUILD_RC=0` both.
- Hashes:
  - `combine_server_dedup_kernel.h`: `419f8a8f6cdfe0763fdf758f8acefea32f951511812ad28f26b52e2094a7fcc1`
  - `combine_entry.h`: `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `elastic.py`: `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `run_r14_node.sh`: `face136d752cbc8b9b12980462baeefad1c3d0772add61441477032e1758b470`
  - `libdeepep_kernels.so` (both): `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `.libs/libshmem.so` (both): `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C...so` ubx1: `c48829f37525d12382d62156106bcc67046123e30ce1a813d526a8ade50e4a3b`; ubx2: `cc97449f956835241be8104d83fedc19e0f446f45f6e7e5afb37e9219e7b74d7`
  - wheel ubx1: size `4853285`, sha256 `a36e12eb14e2a19c5f26added8791e0eb7e083fe48d102307925b505ad571f91`
  - wheel ubx2: size `4853287`, sha256 `f4f98ff9b33b667ad1ffb5dc83c338a15b62e392509e276781e9ea8334988688`
- EP32 ubx1+ubx2 16 NPU each; H4096/E640/K8/normal; Shared Smooth INT8 Dispatch + BF16 Combine/RDMA; StaticKernel on, SuperKernel off, ACL Graph on; L2 refresh + expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment; BS1 `--num-tokens 1 --num-max-tokens-per-rank 512`; warmup 5/iters 10/tail 5. Exact command template in result report.
- Timeline: watcher launched `23:57:18Z` after both nodes 16/16 host NPU idle and zero test processes (ubx2 was busy earlier; watcher only waited); prepare/dispatch.check `23:59:57Z`; combine.check.0 `00:00:07Z`; rank 11 `00:02:42Z`; 31 ranks `00:05:17Z`; own processes stopped at `08:06:24 CST`, no residual test processes.

## Result paths

- ubx1/ubx2: `/data00/zyq/ep32-direct-triple-r14-20261229/bs1/r14_bs1/`
- Build logs: `/data00/zyq/build_r14_node0.log`, `/data00/zyq/build_r14_node1.log`
- Evidence on result branch: `tests/ubx/results/ep32-direct-triple-r14/` (`node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r14_bs1.tar.gz`, `ubx2-bs1-r14_bs1.tar.gz`, `node0_error_excerpt.txt`, `node1_error_excerpt.txt`, `device_pc_excerpt.txt`, `tiling_dump.txt`, `jit_hashes.txt`, `combine_put_kernel.asc`, `combine_put_meta.json`, `combine_put_disasm_pc_window.txt`)

## Missing deliverables (BS1 failed; not claimed passed)

- `combine.check.0` return, Direct Triple row/source mask/source weights/output precision checks not reached.
- Precision/mask/empty route/duplicate TopK/full capacity/variable input length not run.
- BS32/128/256/448/512 not run.
- Clean Combine latency/profile table, rank spread, fastest/slowest rank, cache flushed/unflushed L2 regression gate not produced.
- FM/Clos/RoCE stage timestamps/bytes, continuous replay, SQ/receive buffer wrap not run.

Request: e0c0d74 did not fix the deadlock. R14 PC 0x8688 is again `WAIT_FLAG.V.S` immediately after `VF X4,#29`; please map this vector function in the Group8 `combine_put` JIT path (R13 0x865c -> R14 0x8688) and check for another missing V->S/MTE2 sync or vector-loop hang.
