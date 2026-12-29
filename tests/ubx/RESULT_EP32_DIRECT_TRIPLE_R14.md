# EP32 Direct Triple R14 Result (BS1 gate FAILED)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R14.md`
- Code branch: `agent1/ep32-latest-ep16-migrate @ 55023b5` (protocol), runtime fix `e0c0d74` (`fix(ep32): skip first PreloadDirectRoutes sync wait`, changed `csrc/ubx/kernels/combine_server_dedup_kernel.h` only vs R13 runtime)
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Verdict: **BS1 FAILED at `combine.check.0`.** All 32 ranks passed `dispatch.check` and entered `combine.check.0` at `2026-12-29T00:00:07Z`; rank 11 failed at `00:02:42Z` with TCPStore `check.status` wait timeout and all other 31 ranks failed at `00:05:17Z` with `AclrtSynchronizeDeviceWithTimeout, error code is 507034` / `Vector core execution timed out` / `EZ9999 aivec error`. Device PC remains at `WAIT_FLAG.V.S` after `VF X4,#29`, now at offset `0x8688` (R13 was `0x865c`). The e0c0d74 kernel change compiled (new JIT key/hash), but did not unblock `combine.check.0`. BS32/128/256/448/512 NOT run per BS1 gate.

## Tiling ABI (preserved from R13)

Actual installed `e0c0d74` wheel queried on ubx1 with `torch.npu.set_device(0)`:

- RDMA `rdma=True`: hex `01000000001000008002080b00020008`, fields `bs=1, h=4096, topK=8, experts=640, numMaxTokensPerRank=512, dtype=11 (BFP16), quantMode=0, tilingKey=8` (Group8, matches world32).
- Legacy `rdma=False`: hex `01000000001000008002080b00020000`, same fields, `tilingKey=0`.
- Conclusion: tilingKey=8 ABI remains intact in R14 installed wheel; failure is not the Python tiling key path. Raw dump in `tiling_dump.txt`.

## Build and hashes

- Source `/data00/zyq/ep32-r14-src` on both nodes: R13 runtime tree + `csrc/ubx/kernels/combine_server_dedup_kernel.h` from `e0c0d74`; `build/` removed; clean build with `source /usr/local/Ascend/cann-9.2.T101/set_env.sh; PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH; DEEPEP_NPU_ARCH=Ascend950; SHMEM_ROOT=/data00/zyq/ep32-r14-src/third-party/shmem/install/shmem; /data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`.
- Build `BUILD_RC=0` both nodes.
- Source hashes (both nodes):
  - `csrc/ubx/kernels/combine_server_dedup_kernel.h`: `419f8a8f6cdfe0763fdf758f8acefea32f951511812ad28f26b52e2094a7fcc1`
  - `csrc/ubx/kernels/combine_entry.h`: `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
  - `deep_ep/backends/mesh_clos/elastic.py`: `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `/data00/zyq/run_r14_node.sh`: `face136d752cbc8b9b12980462baeefad1c3d0772add61441477032e1758b470`
- Installed libs:
  - `libdeepep_kernels.so` (both): `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `.libs/libshmem.so` (both): `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `_C...so` ubx1: `c48829f37525d12382d62156106bcc67046123e30ce1a813d526a8ade50e4a3b`; ubx2: `cc97449f956835241be8104d83fedc19e0f446f45f6e7e5afb37e9219e7b74d7`
- Wheels:
  - ubx1: size `4853285`, sha256 `a36e12eb14e2a19c5f26added8791e0eb7e083fe48d102307925b505ad571f91`
  - ubx2: size `4853287`, sha256 `f4f98ff9b33b667ad1ffb5dc83c338a15b62e392509e276781e9ea8334988688`

## Fresh JIT cache (proves R14 kernel change compiled)

- Cache path `/data00/zyq/r14-jit-cache-1798502238` (`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`), fresh `TMPDIR=/data00/zyq/r14-tmp-1798502238`, empty before launch; both nodes identical:
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o`: `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`
  - `combine_put.d08c8e2c2a371fdb3d8c75d0d1d66102/kernel.o`: `4df418d11a6220629e6b1e498880df7dd8a61b703c93d7346d9211381cc8a3e3`
  - `combine_put.../kernel.asc`: `a68b30faee6d7f0c0f5db55ce0ffa3611f4694fd014e19b60b8c930220c7d394`
- R13 had key `combine_put.8d25b472...` / kernel.o `df251b42...`; R14 has a new key `d08c8e2c...` and new kernel.o `4df418d1...`, plus `meta.json` command includes new cache/tmp path, so the e0c0d74 header change was compiled fresh, not an old cache hit. `combine_put_kernel.asc` and `combine_put_meta.json` are included.

## Environment and command

- EP32: ubx1 (`zyq_deepep_ubx1`, ranks 0-15), ubx2 (`zyq_deepep`, ranks 16-31), 16 Ascend 950 per node.
- H4096/E640/K8/normal, BF16 Combine, Shared Smooth INT8 Dispatch, RDMA backend.
- Same command template as R13, revision `e0c0d74`, ports `31202`/`31203`, output `/data00/zyq/ep32-direct-triple-r14-20261229/bs1`, run-name `r14_bs1`, BS1 `--num-tokens 1 --num-max-tokens-per-rank 512`, `--warmup 5 --num-iters 10 --perf-tail 5`, StaticKernel on, SuperKernel off, ACL Graph on, L2 refresh + expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment.

## Timeline (UTC)

- `2026-12-28T23:57:18Z`: watcher launched BS1 only after ubx1 16/16 and ubx2 16/16 host NPU idle and no test processes; ubx2 had been occupied earlier and watcher waited without touching other jobs.
- `23:59:57Z`: all 32 ranks `phase=prepare` and `phase=dispatch.check`.
- `2026-12-29T00:00:07Z`: all 32 ranks `phase=combine.check.0` (all 32 passed dispatch.check).
- `00:02:42Z`: **rank 11** `phase=failed`, `failed_phase=combine.check.0`, `TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms`.
- `00:05:17Z`: **other 31 ranks (0-10, 12-31)** `phase=failed`, `failed_phase=combine.check.0`, `AclrtSynchronizeDeviceWithTimeout, error code is 507034`, `Vector core execution timed out.`, `EZ9999 aivec error ... timeout or trap error`, `retCode=0x30 [vector core timeout]`.
- `08:06:24 CST` (`00:06:24Z`): own R14 processes stopped after all evidence captured; watcher exit `rc0=1 rc1=143`, lock removed; no residual R14 test processes.

## Device PC and JIT disassembly

- `device_pc_excerpt.txt`: `pc start: 0x120041034000`; `current`: node0 `0x12004103c4e4/...c5b8/...c630/...c688` (c688 x24), node1 `...c46c/...c4b4/...c630/...c688` (c688 x24) `...c69c`. Most frequent offset **0x8688**.
- R14 `combine_put/kernel.o` disassembly around PC (`combine_put_disasm_pc_window.txt`):
  - `0x8604: VF X4, #19`
  - `0x8668: VF X4, #29`
  - `0x8684: SET_FLAG_V.S X3`
  - `0x8688: WAIT_FLAG.V.S X3` ← reported stuck PC
- R13 stuck at `0x865c` (`WAIT_FLAG.V.S` after `VF X4,#29`); R14 shifted +0x2c to `0x8688` with the same vector-launch/finish sequence. This indicates vector cores are still not completing the vector function path; the e0c0d74 first-sync skip did not eliminate the deadlock/timeout.

## Result paths

- ubx1: `/data00/zyq/ep32-direct-triple-r14-20261229/bs1/r14_bs1/`; ubx2 same path.
- Build logs: `/data00/zyq/build_r14_node0.log`, `/data00/zyq/build_r14_node1.log`.
- Evidence packaged in `tests/ubx/results/ep32-direct-triple-r14/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r14_bs1.tar.gz`, `ubx2-bs1-r14_bs1.tar.gz`, `node0_error_excerpt.txt`, `node1_error_excerpt.txt`, `device_pc_excerpt.txt`, `tiling_dump.txt`, `jit_hashes.txt`, `combine_put_kernel.asc`, `combine_put_meta.json`, `combine_put_disasm_pc_window.txt`.

## Deliverable checklist

- [x] Build hashes: wheel, `libdeepep_kernels.so`, `_C.so`, `libshmem.so`, changed kernel headers
- [x] Fresh JIT hashes and new key (`combine_put.d08c8e2c...`, kernel.o `4df418d1...`)
- [x] R13 tilingKey=8 / Group8 ABI confirmation preserved
- [x] BS1 gate: all 32 dispatch.check passed, all 32 failed in combine.check.0 (rank 11 TCPStore, 31 ranks 507034)
- [x] Timeline, first failed rank/time, device EZ9999 excerpt, PC offsets and R14 disassembly window
- [ ] combine.check.0 return, Direct Triple row/source mask/weights/output precision checks (not reached)
- [ ] Precision/mask/empty route/duplicate TopK/full capacity/variable input checks (not run)
- [ ] BS32/128/256/448/512 in one process (not run)
- [ ] Clean Combine latency/profile table, rank spread, fastest/slowest rank, cache flushed/unflushed L2 regression gate (not reached)
- [ ] FM/Clos/RoCE stage timestamps/bytes, continuous replay, SQ/receive buffer wrap (not run)
