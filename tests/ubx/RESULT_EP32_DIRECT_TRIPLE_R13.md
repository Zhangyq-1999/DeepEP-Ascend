# EP32 Direct Triple R13 Result (BS1 gate FAILED)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R13.md`
- Code branch: `agent1/ep32-latest-ep16-migrate`
- Protocol commit: `be5790ec70d0bd3a5598b243331653da5c01f7ff` (`docs(ep32): add RDMA tiling ABI protocol r13`)
- Runtime fix commit: `427e144a518a945dd8dcd702cea62e905b7dbc16` (`fix(ep32): pass RDMA tiling mode from combine entry`)
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Result directory: `tests/ubx/results/ep32-direct-triple-r13/`
- Verdict: **BS1 FAILED at `combine.check.0`. All 32 ranks passed `dispatch.check` and entered `combine.check.0` at `2026-12-28T23:16:28Z`. RDMA tiling was actually passed (`tilingKey=8` matching Group8), but rank 11 failed at `23:18:53Z` with TCPStore `check.status` wait timeout and ranks 0-10/12-31 failed at `23:21:38Z` with `AclrtSynchronizeDeviceWithTimeout, error code is 507034` / `Vector core execution timed out` / `EZ9999 aivec error`. The device PC was stuck at `0x865c` (`WAIT_FLAG.V.S`) after a `VF` vector call. Per BS1 gate, BS32/128/256/448/512 were NOT run.**

## Tiling ABI evidence (R13 fix verification)

Actual installed `427e144` wheel queried on ubx1 with `torch.npu.set_device(0)` and `deep_ep._native.require_native("probe").low_latency_combine_tiling(32,1,4096,8,640,"bfloat16",512,rdma=...)`:

- `rdma=True`: hex `01000000001000008002080b00020008`
  - `bs=1`, `h=4096`, `topK=8`, `experts=640`, `numMaxTokensPerRank=512`, `dtype=11` (BFP16), `quantMode=0`, **`tilingKey=8`** (Group8; matches `LlGroupForWorld(32)=8`)
- `rdma=False`: hex `01000000001000008002080b00020000`
  - same fields, **`tilingKey=0`** (legacy key, mismatches Group8)

This confirms R13 passes `rdma=runtime.ll_backend == "rdma"` and the RDMA Combine receives Group8 tilingKey=8; the device entry ABI check no longer has the legacy key=0 mismatch. Raw dump is in `tiling_dump.txt`.

## Build and hashes

- Source tree on both nodes: `/data00/zyq/ep32-r13-src` (R12 source plus `deep_ep/backends/mesh_clos/elastic.py` from `427e144`; `build/` removed before clean build).
- Build setup: `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=/data00/zyq/ep32-r13-src/third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`; both nodes `BUILD_RC=0`.
- Source hashes (both nodes):
  - `deep_ep/backends/mesh_clos/elastic.py`: `ba60ba5629fca01a5ed1094b527cfdcf937cbbdcd9142718bdfd8a867bd594df`
  - `csrc/ubx/kernels/combine_entry.h`: `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
- Installed shared libraries:
  - `deep_ep/libdeepep_kernels.so` (both nodes): `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`
  - `deep_ep/.libs/libshmem.so` (both nodes): `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `deep_ep/_C.cpython-311-x86_64-linux-gnu.so`:
    - ubx1: `1886645ad5620fc568bb4838a8b0df39685da460e24f0fa582b9abd39a4284eb`
    - ubx2: `9d3caaee5fe6dc4f6bbc66bb4fe5a89e785a8047e1d39e06c5112d76291dc04e`
- Wheel:
  - ubx1: size `4853136`, sha256 `22095beddbccf162dfebdb9af6be65422aba1ae7821461e87b928be7643db7e0`
  - ubx2: size `4853137`, sha256 `27cd6a01db32ac1bd89668e549cdb1f7e4b11f229547449b371f4bf086a0b82c`
- Run script on both nodes `/data00/zyq/run_r13_node.sh`: sha256 `20471e615fa0d7aec2b6e84161c91b4ac08a85ad9ebe70d890cfb140e989a22b`

## JIT cache (fresh unique directory, no R12 reuse)

- Cache directory: `/data00/zyq/r13-jit-cache-1798499624` (`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`), fresh `TMPDIR=/data00/zyq/r13-tmp-1798499624`, created empty before launch.
- Both ubx1 and ubx2 generated identical entries:
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o`: `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7` (same as R10/R11/R12)
  - `dispatch.../kernel.asc`: `7321c30b6d4caee92c63e5d824b9ecee08dc5fcf54f81867fce2241f5c0cba86`
  - `combine_put.8d25b472a74aafa7403cdca6965bdc0d/kernel.o`: `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
  - `combine_put.../kernel.asc`: `a68b30faee6d7f0c0f5db55ce0ffa3611f4694fd014e19b60b8c930220c7d394`
- `combine_put/kernel.o` hash equals R12 because R13 only changed the Python tiling argument, no kernel source change; a new empty cache directory was used and `meta.json` records a compile from the new path (`/data00/zyq/r13-jit-cache-1798499624/tmp/...`), so R12 cache was not reused. Kernel leaf source and meta are included in `combine_put_kernel.asc` and `combine_put_meta.json`.

## Environment and exact command

- Nodes: ubx1 (`zyq_deepep_ubx1`, 16 NPUs) + ubx2 (`zyq_deepep`, 16 NPUs), EP32 2x16 ranks.
- Shape: H4096, E640, K8, normal route, Shared Smooth INT8 Dispatch + BF16 Combine, RDMA backend.
- Command per node as executed by `/data00/zyq/run_r13_node.sh`:

```bash
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1
export DEEPEP_SHMEM_ENDPOINT="tcp://28.138.108.122:31103"
export ASCEND_RT_VISIBLE_DEVICES=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
export DEEPEP_LL_RUN_REVISION=427e144
export EP_JIT_CACHE_DIR=/data00/zyq/r13-jit-cache-1798499624 DJ_JIT_CACHE_DIR=/data00/zyq/r13-jit-cache-1798499624
export TMPDIR=/data00/zyq/r13-tmp-1798499624
exec timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --smooth shared --backend rdma --num-processes 16 --num-nodes 2 \
  --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31102 \
  --num-tokens 1 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-direct-triple-r13-20261229/bs1 --run-name r13_bs1
```

- BS1 only (`--num-tokens 1`) per BS1 gate; StaticKernel on, SuperKernel off, ACL Graph on, L2 unrelated data refresh + effective expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment.

## Timeline and failure evidence (UTC)

- `2026-12-28T23:13:44Z`: watcher launched BS1 exclusively after ubx1=16/16, ubx2=16/16 host NPU idle and zero test processes. (ubx2 was busy earlier and watcher waited without touching other jobs.)
- `23:16:18Z`: all 32 ranks `phase=prepare`, then `phase=dispatch.check`.
- `23:16:28Z`: all 32 ranks `phase=combine.check.0` (`dispatch.check` passed on all 32 ranks; all reached Combine check).
- `23:18:53Z`: **rank 11** `phase=failed, failed_phase=combine.check.0`:
  - `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/6400c0051e67428da5ed1d7bb64b0015/collective/14/result`
- `23:21:38Z`: **other 31 ranks (0-10, 12-31)** `phase=failed, failed_phase=combine.check.0`:
  - `RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:663 NPU function error: AclrtSynchronizeDeviceWithTimeout, error code is 507034`
  - `[Error]: Vector core execution timed out.`
  - `EZ9999: Internal error! ... aivec error, core id is ..., error code = 0 ... errorStr: timeout or trap error. subErrType: 0x4.`
  - `An error occurred in the kernel task, retCode=0x30, [vector core timeout].`
- Device PC evidence from logs (`device_pc_excerpt.txt`): all reported errors have `pc start: 0x120041034000`, `current: 0x12004103c604 / 0x12004103c638 / 0x12004103c648 / 0x12004103c65c / 0x12004103c66c` (most frequent `0x12004103c65c`, i.e. **offset `0x865c`** from entry `0x120041034000`).
- JIT disassembly of `combine_put/kernel.o` around offset `0x865c` (`combine_put_disasm_pc_window.txt`):
  - `0x85d8`: `VF X4, #19`
  - `0x85e0`: `JUMPI ...+0x8644`
  - `0x863c`: `VF X4, #29`
  - `0x8658`: `SET_FLAG_V.S X3`
  - `0x865c`: `WAIT_FLAG.V.S X3`  ← reported stuck PC
- The device is stuck waiting on the vector-to-scalar completion flag (`WAIT_FLAG.V.S`) after the `VF` vector function calls, consistent with vector core timeout 507034 and the 5m10s device synchronization timeout. The stale entries/PC offsets 0x8604/0x8638/0x8648/0x866c are adjacent instructions in the same vector-launch/wait sequence.
- After all 32 failure records were captured, own R13 processes on port 31102 were terminated at `07:22:05 CST` (`23:22:05Z`), final watcher `rc0=143 rc1=143`; no residual R13 test processes (`pgrep -fc '[t]est_ep_low_latency.py'` == 0 on both nodes). No BS32+ was started because BS1 gate failed.
- No `507035`, MTE non-atomic unaligned error, SQ wrap, or `pair8_plan`/FirstHop/Terminal error was observed.

## Result paths

- ubx1: `/data00/zyq/ep32-direct-triple-r13-20261229/bs1/r13_bs1/` (ranks 0-15 progress files, loaded_rank_*.json, cases.json)
- ubx2: `/data00/zyq/ep32-direct-triple-r13-20261229/bs1/r13_bs1/` (ranks 16-31)
- Build logs: `/data00/zyq/build_r13_node0.log`, `/data00/zyq/build_r13_node1.log`
- Packaged evidence in `tests/ubx/results/ep32-direct-triple-r13/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r13_bs1.tar.gz`, `ubx2-bs1-r13_bs1.tar.gz`, `node0_error_excerpt.txt`, `node1_error_excerpt.txt`, `device_pc_excerpt.txt`, `tiling_dump.txt`, `jit_hashes.txt`, `combine_put_kernel.asc`, `combine_put_meta.json`, `combine_put_disasm_pc_window.txt`.

## Protocol deliverable checklist (missing due to BS1 failure)

- [x] Build hashes: wheel, `libdeepep_kernels.so`, `_C.so`, `libshmem.so`, `combine_entry.h`
- [x] Fresh JIT `dispatch`/`combine_put` sha256 and meta showing new compile cache path
- [x] Actual tiling fields including `tilingKey`: `bs=1,h=4096,topK=8,experts=640,numMaxTokensPerRank=512,tilingKey=8` (RDMA) vs legacy `tilingKey=0`
- [x] Exact command, environment, node/rank layout, result paths
- [x] BS1 gate status: `dispatch.check` passed on 32 ranks; `combine.check.0` did not return (rank 11 TCPStore timeout; 31 ranks 507034 vector core timeout)
- [x] Device error excerpt, entry PC / PC offsets, JIT kernel leaf source + disassembly window around failing PC
- [ ] `combine.check.0` return and Direct Triple row `[source_rank, source_token, topk_slot]` validation (not reached)
- [ ] source mask, source weights, output precision validation (not reached)
- [ ] Dispatch/Combine end-to-end precision, mask, empty route, duplicate TopK, full capacity, variable input length checks
- [ ] BS32/128/256/448/512 in one initialized process (not run per BS1 gate)
- [ ] Clean Combine latency table, per-rank mean, rank spread, fastest/slowest rank (no Combine result)
- [ ] FM/Clos/RoCE first/last WQE submit/arrive, local partial reduction, subtotal return, DIRECT arrival, final reduction, bytes/effective bandwidth
- [ ] Continuous multi-round replay, SQ / receive buffer wrap
- [ ] Cache flushed vs unflushed comparison and L2 regression gate (not reached)
