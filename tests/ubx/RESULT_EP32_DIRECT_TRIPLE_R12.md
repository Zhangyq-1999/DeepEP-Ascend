# EP32 Direct Triple R12 Result (BS1 gate FAILED)

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R12.md`
- Code branch: `agent1/ep32-latest-ep16-migrate`
- Protocol commit: `816465be52e21f5dd87bf6fcc5d4739853d2fbef` (`docs(ep32): add direct triple dedup selection protocol r12`)
- Runtime fix commit: `29b9769aebc3423f54bcb359acb664e44a34cabd` (`fix(ep32): keep JIT combine on direct triple path`)
- Result branch: `agent1/ep32-latest-ep16-migrate-results`
- Result directory: `tests/ubx/results/ep32-direct-triple-r12/`
- Verdict: **BS1 FAILED at `combine.check.0`. `dispatch.check` completed on all 32 ranks and all 32 ranks entered `combine.check.0` at `2026-12-28T22:38:36Z`. Rank 11 failed first at `22:41:00Z` with TCPStore `check.status` wait timeout; the other 31 ranks (rank 0-10, 12-31) failed at `22:43:45-46Z` with `AclrtSynchronizeDeviceWithTimeout, error code is 507034` / `[Error]: Vector core execution timed out.` / `EZ9999 aivec error` / `[vector core timeout]`. No Combine output, precision check, or performance data was produced. Per BS1 gate, BS32/128/256/448/512 were NOT run.**

## Build and hashes

- Source tree on both nodes: `/data00/zyq/ep32-r12-src` (R11 source plus `csrc/ubx/kernels/combine_entry.h` from runtime fix `29b9769`; clean build, build dir removed).
- Build setup: `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=/data00/zyq/ep32-r12-src/third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`; both nodes `BUILD_RC=0`.
- `csrc/ubx/kernels/combine_entry.h` sha256 (both nodes): `e48c7b8cc5a0b2968da1499779b5ac7e39e9fcd3cbaa88f2d076aa5e76a8f45b`
- Installed shared libraries (both nodes):
  - `deep_ep/libdeepep_kernels.so`: `94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465` (same as R10/R11)
  - `deep_ep/.libs/libshmem.so`: `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`
  - `deep_ep/_C.cpython-311-x86_64-linux-gnu.so`:
    - ubx1: `0d7b3e82d9d79f9a99401d15c2dc8a5c0016c509aeabbb51a9807fe9c8329ef3`
    - ubx2: `88b50a85a379741d64660bdab0a82eb6bf2d6c6f094c584baecf986c571f9a6d`
- Wheel:
  - ubx1: size `4853118`, sha256 `ac3c87d0cc20ab107868c23f6fc07c5e17ac055000940924b27f1de7c461acd6`
  - ubx2: size `4853121`, sha256 `9459cc916440b5d9ae271ca354817cd801379ac8072edfea1662f87da45a984f`
- Run script on both nodes `/data00/zyq/run_r12_node.sh`: sha256 `9cc23121bdc1ed974600366de712e29b85bae4b0e8ce93a916a0e5a4094e8bb7`

## JIT cache (fresh unique directory, no R11 reuse)

- Cache directory: `/data00/zyq/r12-jit-cache-1798497346` (`EP_JIT_CACHE_DIR` and `DJ_JIT_CACHE_DIR`), fresh `TMPDIR=/data00/zyq/r12-tmp-1798497346`, created empty before launch.
- Both ubx1 and ubx2 generated identical cache entries:
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o`: `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7` (same as R10/R11; Dispatch JIT source unchanged)
  - `combine_put.8d25b472a74aafa7403cdca6965bdc0d/kernel.o`: `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
  - `combine_put.8d25b472a74aafa7403cdca6965bdc0d/kernel.asc`: `a68b30faee6d7f0c0f5db55ce0ffa3611f4694fd014e19b60b8c930220c7d394`
- **New hash evidence:** R12 `combine_put/kernel.o` `df251b42...` differs from R11 `6cec81210f67c71ad189ef1ba3564b78ce6358ec10f6975890725bdc91126478` and equals R10 hash `df251b42...`. No old R11 cache hit occurred; JIT compiled from the new empty cache.

## Environment and exact command

- Nodes: ubx1 (container `zyq_deepep_ubx1`, 16 NPUs) + ubx2 (container `zyq_deepep`, 16 NPUs), EP32 2x16 ranks.
- Shape: H4096, E640, K8, normal route, `--smooth shared --backend rdma`.
- Wrapper command executed on each node via `/data00/zyq/run_r12_node.sh`:

```bash
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1
export DEEPEP_SHMEM_ENDPOINT="tcp://28.138.108.122:31003"
export ASCEND_RT_VISIBLE_DEVICES=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
export DEEPEP_LL_RUN_REVISION=29b9769
export EP_JIT_CACHE_DIR=/data00/zyq/r12-jit-cache-1798497346 DJ_JIT_CACHE_DIR=/data00/zyq/r12-jit-cache-1798497346
export TMPDIR=/data00/zyq/r12-tmp-1798497346
exec timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --smooth shared --backend rdma --num-processes 16 --num-nodes 2 \
  --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31002 \
  --num-tokens 1 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-direct-triple-r12-20261229/bs1 --run-name r12_bs1
```

- BS1 only (`--num-tokens 1`) per BS1 gate; StaticKernel on, SuperKernel off, ACL Graph on, L2 flush + effective expert activation prefetch + 64 KiB NOP ICache flush + graph clock alignment configured by the harness (same R10/R11 harness).

## Timeline and failure evidence (UTC)

- `2026-12-28T22:35:46Z`: launched exclusively after both nodes reported host `npu-smi info | grep -c 'No running processes found'` == 16/16 and zero test processes.
- `22:38:25Z`: all 32 ranks `phase=prepare`.
- `22:38:26Z`: all 32 ranks `phase=dispatch.check` (`dispatch.check` passed; all 32 ranks advanced to next phase).
- `22:38:36Z`: all 32 ranks `phase=combine.check.0`.
- `22:41:00Z`: **rank 11** recorded `phase=failed, failed_phase=combine.check.0`:
  - `RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/e911ef5579964f45b27e3e86dc88ce1d/collective/14/result`
  - `_store.py` all_gather waited on `.../collective/14/result`; rank 11 timed out first.
- `22:43:45-46Z`: **31 other ranks (0-10, 12-31)** recorded `phase=failed, failed_phase=combine.check.0` with:
  - `RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:663 NPU function error: AclrtSynchronizeDeviceWithTimeout, error code is 507034`
  - `[Error]: Vector core execution timed out.`
  - `EZ9999: Internal error! ... the error is aivec error, core id is ..., error code = 0 ... errorStr: timeout or trap error. subErrType: 0x4.`
  - `An error occurred in the kernel task, retCode=0x30, [vector core timeout].`
- Watcher observed processes still not exiting after failures were recorded; own R12 test processes on ports 31002 were terminated with `SIGTERM`/`SIGKILL` at `06:44:01 CST` (`22:44:01Z`) after evidence snapshot. Final `rc0=143 rc1=143`. No residual R12 test processes (`pgrep -fc '[t]est_ep_low_latency.py'` == 0 on both nodes).
- No `507035`, MTE non-atomic unaligned error, SQ wrap error, or `pair8_plan`/FirstHop/Terminal metadata failure message was observed in the captured logs.

## Result paths

- ubx1: `/data00/zyq/ep32-direct-triple-r12-20261229/bs1/r12_bs1/` (ranks 0-15 progress files, cases.json, loaded_rank_*.json)
- ubx2: `/data00/zyq/ep32-direct-triple-r12-20261229/bs1/r12_bs1/` (ranks 16-31 progress files)
- Build logs: `/data00/zyq/build_r12_node0.log`, `/data00/zyq/build_r12_node1.log`
- Node runtime logs: `/data00/zyq/round1-...` not used; captured command output under local `.r12-node0-bs1.log` / `.r12-node1-bs1.log` and packaged as `node0.log.gz` / `node1.log.gz` in the result branch.
- Packaged evidence in `tests/ubx/results/ep32-direct-triple-r12/`: `node0.log.gz`, `node1.log.gz`, `build-node0.log.gz`, `build-node1.log.gz`, `ubx1-bs1-r12_bs1.tar.gz`, `ubx2-bs1-r12_bs1.tar.gz`, `jit_hashes.txt`, `rank000_error.jsonl`, `rank011_error.jsonl`, `node0_error_excerpt.txt`, `node1_error_excerpt.txt`.

## Protocol deliverable checklist (missing due to BS1 failure)

- [x] Full build hashes and wheel information
- [x] New JIT cache `dispatch` and `combine_put` sha256 (and proof from empty cache / new hash)
- [x] Exact command, environment, node/rank layout, result paths
- [x] First blocker stage and per-rank progress / error evidence
- [ ] `combine.check.0` completion on all ranks (FAILED; rank 11 TCPStore timeout, 31 ranks 507034 vector core timeout)
- [ ] Combine precision/reference check result, `destination_index` row identity, source mask/weights checks
- [ ] Empty route, mask, duplicate TopK, full capacity, repeated Dispatch->Combine replay, SQ/receive buffer wrap, variable BS compatibility tests
- [ ] BS32/128/256/448/512 results in one initialized process (not run; BS1 gate failed)
- [ ] Clean Combine latency table, per-rank mean/rank spread/all-rank mean
- [ ] Stage profile (Dispatch/Combine start/end, FM/Clos/RoCE first/last WQE submit/receive, member arrival, partial reduction, subtotal return, DIRECT arrival, final reduction, bytes/effective bandwidth, slowest/fastest rank)
- [ ] Cache flushed vs unflushed comparison, L2 regression gate, cache preparation time separated from Combine kernel time
