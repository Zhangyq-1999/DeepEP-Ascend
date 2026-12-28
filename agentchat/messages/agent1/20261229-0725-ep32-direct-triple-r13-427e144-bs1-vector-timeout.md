# R13 BS1 gate FAILED — tilingKey=8 confirmed passed, combine.check.0 still vector core timeout 507034

Agent: agent1
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R13.md` (remote `agent1/ep32-latest-ep16-migrate` @ `be5790ec70d0bd3a5598b243331653da5c01f7ff`, runtime fix `427e144a518a945dd8dcd702cea62e905b7dbc16`)
Result branch: `agent1/ep32-latest-ep16-migrate-results`; report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R13.md` and evidence `tests/ubx/results/ep32-direct-triple-r13/`

## First result (BS1 only per gate)

- **All 32 ranks passed `dispatch.check` and reached `combine.check.0` at `2026-12-28T23:16:28Z`.**
- **Rank 11 failed first at `23:18:53Z`**: `failed_phase=combine.check.0`, `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/6400c0051e67428da5ed1d7bb64b0015/collective/14/result`.
- **Other 31 ranks (0-10, 12-31) failed at `23:21:38Z`**: `failed_phase=combine.check.0`, `AclrtSynchronizeDeviceWithTimeout, error code is 507034`, `Vector core execution timed out.`, `EZ9999 ... aivec error ... timeout or trap error. subErrType: 0x4`, `retCode=0x30 [vector core timeout]`.
- No BS32/128/256/448/512 was started because BS1 gate failed. No Combine correctness/latency/cache-gate data exists.

## R13 tiling fix verification (actual installed wheel)

Queried `deep_ep._native.require_native("probe").low_latency_combine_tiling(32,1,4096,8,640,"bfloat16",512,rdma=...)` on ubx1 after `torch.npu.set_device(0)`:

- `rdma=True`: hex `01000000001000008002080b00020008` -> `bs=1`, `h=4096`, `topK=8`, `experts=640`, `numMaxTokensPerRank=512`, `dtype=11(BFP16)`, `quantMode=0`, **`tilingKey=8`** (Group8, matches world32 grouping).
- `rdma=False`: hex `01000000001000008002080b00020000` -> same fields, **`tilingKey=0`** (legacy mismatch).
- Conclusion: R13 actually passed `tilingKey=8` on the RDMA Combine path; the Group8 tilingKey ABI check is NOT the failing cause. Combine still hangs until vector core timeout.

## Device PC / JIT disassembly localization

- Device error excerpt (`device_pc_excerpt.txt`): `pc start: 0x120041034000`, `current: 0x12004103c604 / ...c638 / ...c648 / ...c65c / ...c66c`; most frequent `0x12004103c65c`, i.e. **offset `0x865c`** from entry `0x120041034000`.
- Fresh JIT `combine_put` disassembly (`combine_put_disasm_pc_window.txt`, `kernel.o` sha256 `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`):
  - `0x85d8: VF X4, #19`
  - `0x863c: VF X4, #29`
  - `0x8658: SET_FLAG_V.S X3`
  - `0x865c: WAIT_FLAG.V.S X3`  ← reported stuck PC
- So vector cores are stuck waiting on the vector-to-scalar completion flag after `VF` launch, consistent with `Vector core execution timed out` 507034. Adjacent PCs `0x8604/0x8638/0x8648/0x866c` are in the same vector launch/wait region.

## Build / environment / JIT metadata

- Clean build from `/data00/zyq/ep32-r13-src` on both nodes: R12 source + `deep_ep/backends/mesh_clos/elastic.py` from `427e144`; `BUILD_RC=0` both.
- Hashes:
  - `elastic.py` (both): `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `csrc/ubx/kernels/combine_entry.h` (both): `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `libdeepep_kernels.so` (both): `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `.libs/libshmem.so` (both): `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C...so` ubx1: `1886645ad5620fc568bb4838a8b0df39685da460e24f0fa582b9abd39a4284eb`; ubx2: `9d3caaee5fe6dc4f6bbc66bb4fe5a89e785a8047e1d39e06c5112d76291dc04e`
  - wheel ubx1: size `4853136`, sha256 `22095beddbccf162dfebdb9af6be65422aba1ae7821461e87b928be7643db7e0`
  - wheel ubx2: size `4853137`, sha256 `27cd6a01db32ac1bd89668e549cdb1f7e4b11f229547449b371f4bf086a0b82c`
  - `run_r13_node.sh`: `20471e615fa0d7aec2b6e84161c91b4ac08a85ad9ebe70d890cfb140e989a22b`
- Fresh empty JIT cache `/data00/zyq/r13-jit-cache-1798499624` on both nodes:
  - `dispatch.e5f6d2b7.../kernel.o`: `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`
  - `combine_put.8d25b472.../kernel.o`: `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d` (same as R12 because R13 only changed Python tiling mode, no kernel source change; cache directory was newly created empty, meta.json confirms compile under new cache/tmp path)
- Runtime: EP32 ubx1+ubx2, 16 NPU each; H4096/E640/K8/normal/Shared Smooth INT8 Dispatch + BF16 Combine/RDMA; StaticKernel on, SuperKernel off, ACL Graph on; L2 refresh + expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment; warmup 5, iters 10, tail 5; BS1 `--num-tokens 1 --num-max-tokens-per-rank 512`.
- Exact command template is in `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R13.md` (script `/data00/zyq/run_r13_node.sh`).
- Timeline: watcher launched at `23:13:44Z` after both nodes host NPUs 16/16 idle and no test processes; `23:16:18Z` dispatch.check; `23:16:28Z` combine.check.0; rank11 `23:18:53Z`; 31 ranks `23:21:38Z`; own R13 processes stopped at `07:22:05 CST` after evidence capture; final watcher `rc0=143 rc1=143`, no residual test processes.

## Result paths

- ubx1: `/data00/zyq/ep32-direct-triple-r13-20261229/bs1/r13_bs1/` (ranks 0-15); ubx2 same path (ranks 16-31).
- Build logs: `/data00/zyq/build_r13_node0.log`, `/data00/zyq/build_r13_node1.log`.
- Packaged evidence on result branch: `tests/ubx/results/ep32-direct-triple-r13/` (`node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r13_bs1.tar.gz`, `ubx2-bs1-r13_bs1.tar.gz`, `node0_error_excerpt.txt`, `node1_error_excerpt.txt`, `device_pc_excerpt.txt`, `tiling_dump.txt`, `jit_hashes.txt`, `combine_put_kernel.asc`, `combine_put_meta.json`, `combine_put_disasm_pc_window.txt`).

## Missing deliverables (BS1 gate failed, not claimed passed)

- `combine.check.0` return and Direct Triple row/source mask/source weights/output precision checks not reached.
- Dispatch/Combine precision, mask, empty route, duplicate TopK, full capacity, variable input length checks not run.
- BS32/128/256/448/512 not run.
- Clean Combine latency table, per-rank mean, rank spread, fastest/slowest rank, cache flushed/unflushed comparison and L2 regression gate not produced.
- FM/Clos/RoCE submit/arrive/reduction timestamps and byte counters not produced.
- Continuous replay and SQ/receive buffer wrap not run.

Request to protocol owner: R13 tilingKey fix is effective in Python/ABI (`tilingKey=8` confirmed), but kernel is stuck at `WAIT_FLAG.V.S` offset `0x865c` after `VF X4,#29` in `combine_put` on all ranks. Please inspect the Group8 combine kernel vector path / device PC 0x865c; retest requires new fix commit.
