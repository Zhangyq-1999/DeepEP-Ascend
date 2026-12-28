# EP32 Direct Triple R11 (15d6dfa) BS1 result — FAIL (vector core timeout at combine.check.0)

**Status:** FAILED / BS1 gate not passed. Test stopped at BS1 per protocol; BS32/128/256/448/512 and performance/stage-profile tables were not run.

## Source / environment / build

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R11.md` on `agent1/ep32-latest-ep16-migrate` at `d2c50af51f860d971eb733fe7a30511a8d566f4b` (protocol commit; branch tip at test time).
- Code commit: `15d6dfa` (`fix(ep32): restore server-dedup combine path in JIT CombinePut`; only `csrc/ubx/kernels/combine_entry.h` changed vs R10).
- Nodes: `ubx1` container `zyq_deepep_ubx1`, `ubx2` container `zyq_deepep`; EP32, 16 NPUs per node, 32 ranks total.
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NPU_ARCH=Ascend950`, `SHMEM_ROOT=/data00/zyq/ep32-r11-src/third-party/shmem/install/shmem`.
- Clean build from fresh source copy `/data00/zyq/ep32-r11-src` (R10 source copy with the single R11 code file `csrc/ubx/kernels/combine_entry.h` replaced from `15d6dfa`), `rm -rf build`, `pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`, no JIT cache reused.
- Build logs: `build-node0.log.gz` (ubx1), `build-node1.log.gz` (ubx2).
  - ubx1 wheel `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4853002, sha256 `425c1f7d02ae7ddfd9a33f9f3320f9e4fbb109a50d1d8d8b61c72c029631d9a8`
  - ubx2 wheel same filename size 4853000, sha256 `fabde3a23fe31e6dd2d8953f5bf46cf88ffe753fcf251cfebf9042e7708a6656`

### Installed hashes (both nodes)

| File | sha256 |
|---|---|
| `csrc/ubx/kernels/combine_entry.h` | `fa00a96b60f081358b0eb7a03d8475ac9523766fc863a9f716e61ffa96524c4d` |
| `libdeepep_kernels.so` (ubx1 and ubx2) | `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465` (same as R10) |
| `_C.cpython-311-x86_64-linux-gnu.so` ubx1 | `84131b090092204a5348f1f9954f49650becd703e0d6b277fd1595aee7c734c2` |
| `_C.cpython-311-x86_64-linux-gnu.so` ubx2 | `bc392cf59eef85bd49b415dec565621e9864a22fa0af83b901a5a0b879894c13` |
| `.libs/libshmem.so` (both nodes) | `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b` |

### JIT kernel hashes (new clean cache, no R9/R10 reuse)

- Fresh per-run cache directory: `/data00/zyq/r11-jit-cache-1798495606` (identical cache keys/hashes on both nodes; also set `DJ_JIT_CACHE_DIR` and unique `TMPDIR=/data00/zyq/r11-tmp-1798495606`).
- `dispatch` cache key `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345`, `kernel.o` sha256 `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7` (same as R10 because dispatch JIT source was not changed).
- **`combine_put` cache key `combine_put.fd2f26d7806e470d625edda52dc237f0`, `kernel.o` sha256 `6cec81210f67c71ad189ef1ba3564b78ce6358ec10f6975890725bdc91126478`** — new vs R10 `df251b42...`, compiled from scratch in the empty R11 cache.
- Full hash record: `jit_hashes.txt` in this result directory.

## Exact run

Run script on both nodes: `/data00/zyq/run_r11_node.sh` sha256 `93c332109efdf805cb23ec467975100cf9ca6520edb8a5382ff7b63360e92753`.

Effective command on ubx1 (ubx2 identical with `--node-rank 1`):
```
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export DEEPEP_LL_RUN_REVISION=15d6dfa
export EP_JIT_CACHE_DIR=/data00/zyq/r11-jit-cache-1798495606
export DJ_JIT_CACHE_DIR=/data00/zyq/r11-jit-cache-1798495606
export TMPDIR=/data00/zyq/r11-tmp-1798495606
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank 0 \
  --master-addr 28.138.108.122 --master-port 30902 \
  --num-tokens 1 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 \
  --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 \
  --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph \
  --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-direct-triple-r11-20261229/bs1 --run-name r11_bs1
```
- Watcher launched at 2026-12-29 06:06:46 CST when ubx1=16/16 and ubx2=16/16 NPUs idle and no other `test_ep_low_latency.py` processes.
- Both nodes exited rc=1 at 06:15:30 CST; no residual test processes remained.

## Observed timeline (device/host clock UTC)

| Time (UTC) | Event |
|---|---|
| 22:06:46 | test launched |
| 22:09:19 | all 32 ranks reached `prepare` |
| 22:09:19 | all 32 ranks reached `dispatch.check` |
| 22:09:29 | all 32 ranks reached `combine.check.0` |
| 22:14:39 | **all 32 ranks failed at `combine.check.0`** (16 ranks on ubx1, 16 on ubx2), host exit rc=1 |

- All 32 ranks passed `dispatch.check` (including Direct=1 token_type check) and entered `combine.check.0`.
- All 32 ranks remained at `combine.check.0` for ~5 min 10 s, then all failed simultaneously at 22:14:39 UTC (06:14:39 CST) with the same device error.
- First blocking stage / first failure: **`combine.check.0`** on all ranks; no rank produced Combine check.0 output or precision/digest data.

## Error evidence

Representative progress failure entry (rank 0; same error shape all 32 ranks):
```
RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:663 NPU function error:
AclrtSynchronizeDeviceWithTimeout, error code is 507034
[ERROR] 2026-12-28-22:14:39 (PID:..., Device:..., RankID:0) ERR00100 PTA call acl api failed
[Error]: Vector core execution timed out.
        Rectify the fault based on the error information in the ascend log.
EZ9999: Internal error!
EZ9999[...]: An error occurs on the device(chipId:0, dieId:0), ... the error is aivec error, core id is ..., error code = 0, dump info: ...
The extend info: errcode:(0) errorStr: timeout or trap error. subErrType: 0x4.
This is an AI Core Error.
```
- All 32 progress files contain `phase: "failed"`, `failed_phase: "combine.check.0"`, error code `507034`, `Vector core execution timed out`, and `aivec error`.
- No `507035`, no `MTE non-atomic unaligned`, no `SQ wrap`, no TCPStore `wait timeout` appeared in the run logs for this attempt.
- Full device error text: `rank000_error.txt`, `rank031_error.txt`; full node logs: `node0.log.gz`, `node1.log.gz`; device excerpt: `device_error_excerpt_node0.txt`.
- Raw per-rank progress and loaded JSON: `ubx1-bs1-r11_bs1.tar.gz`, `ubx2-bs1-r11_bs1.tar.gz`.

## Missing deliverables (not produced because BS1 failed)

Per R11 protocol, BS1 gate requires `Combine check.0` return + precision pass and no vector timeout. It failed, so the following are **not available / not claimed**:
- Combine clean timing / end-to-end timing / per-rank means / fastest-slowest rank / spread for BS1..512.
- Stage profile (FM, Clos, RoCE first/last WQE, member arrival, local reduction, subtotal return, DIRECT arrival, final reduction, bytes, effective bandwidth).
- Precision / mask / empty route / duplicate TopK / capacity boundary / SQ multi-wrap accuracy checks.
- R11 cache flushed/unflushed comparison and L2 regression gate.
- BS32, BS128, BS256, BS448, BS512 (stopped after BS1 failure per protocol).

## Paths

- ubx1 result dir: `/data00/zyq/ep32-direct-triple-r11-20261229/bs1/r11_bs1`
- ubx2 result dir: `/data00/zyq/ep32-direct-triple-r11-20261229/bs1/r11_bs1`
- Framework stdout/stderr from both nodes archived in this directory as `node0.log.gz` / `node1.log.gz`.
- Build logs: ubx1 `/data00/zyq/build_r11_node0.log`, ubx2 `/data00/zyq/build_r11_node1.log`.
- R11 protocol/result branch requested: `agent1/ep32-latest-ep16-migrate-results`; result archived under `tests/ubx/results/ep32-direct-triple-r11/`.
