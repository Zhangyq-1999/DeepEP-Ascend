# EP32 EP16 Migration R19 Result

## Status

**FAIL — stopped at the BS1 gate during Combine JIT compilation (`combine.check.0`).**
All 32 ranks (ubx1 ranks 0-15, ubx2 ranks 16-31) reached `dispatch.check` then failed while JIT-compiling the Combine kernel during `combine.check.0`. No Combine kernel ran, so there is no Combine precision/performance/profile data and, per the protocol, BS `32/128/256/448/512` were not started.

## Branches and commits

- Protocol / code branch: `agent1/ep32-ep16-full-migrate-r19` @ `8456e50536f7e646e0c67cba31a8e661b72648a4`
- Code under test: `ceba5a5` (relay marker fix, branch commit `8456e50`, on top of R18 base `1c41ecf90d01a32b2a26b401640a235b68ce66ad`)
- Remote branch advanced during reporting to `7d4a6bb` (dispatch token relay dedup/prepack). A subsequent clean build of `7d4a6bb` on both nodes failed in host C++ compilation of `dispatch.hpp`; see the update section below. This report first records the completed BS1 run on `8456e50`.
- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R19.md` (R19 tip adds relay dedup/prepack profiling fields; failing Combine files unchanged)
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results`
- Raw result directory: `tests/ubx/results/ep32-ep16-migration-r19/`

## Build / environment

- Nodes: ubx1 container `zyq_deepep_ubx1` (ranks 0-15), ubx2 container `zyq_deepep` (ranks 16-31), EP32 = 2 x 16 NPU.
- CANN: `/usr/local/Ascend/cann-9.2.T101/set_env.sh`; `DEEPEP_NPU_ARCH=Ascend950`.
- Python: `/data00/zyq/ep32-round5-venv/bin/python` (Python 3.11).
- Clean build both nodes from `agent1/ep32-ep16-full-migrate-r19` @ `8456e50` succeeded:
  `Successfully built ascend-deepep`, `Successfully installed ascend-deepep-0.1.0.dev5`.
- Fresh JIT cache: `/data00/zyq/r19-jit-cache-1798511838` (`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR`), fresh `TMPDIR=/data00/zyq/r19-tmp-1798511838`.
- Source/build hashes: `source_and_build_hashes.txt`.

### Harness note (important)

The R19 branch's own `tests/elastic/test_ep_low_latency.py` rejects `--smooth shared` for a combined Dispatch+Combine run (it only permits `smooth` in dispatch-only mode) and does not expose L2/ICache flush, activation prefetch, or stage-profiling options required by the R19 protocol. To execute the protocol's required combined **Shared Smooth INT8 Dispatch + BF16 Combine** path, the `tests/elastic/test_ep_low_latency.py` from branch `agent1/ep32-latest-ep16-migrate` @ `62cb81f5965a3261abb8abb90ea82b850266dcf5` (R17) was copied into both nodes' `/data00/zyq/ep32-r19-src/tests/elastic/test_ep_low_latency.py` (sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`). The compiled DeepEP source itself is unmodified R19 source (`ceba5a5`); the reported compile failure is in R19 kernel source `combine_server_dedup_reduce.h` and is independent of the harness.

### Command (both nodes, rank0 ubx1 / rank1 ubx2)

Registry/cache:
```
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export EP_JIT_CACHE_DIR=/data00/zyq/r19-jit-cache-1798511838
export DJ_JIT_CACHE_DIR=/data00/zyq/r19-jit-cache-1798511838
export TMPDIR=/data00/zyq/r19-tmp-1798511838
```
Run:
```
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --smooth shared --backend rdma --num-processes 16 --num-nodes 2 \
  --node-rank <0|1> --master-addr 28.138.108.122 --master-port 31362 \
  --num-tokens 1 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode stream --clock-align-lead-us 2000000 \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-full-migrate-r19-20261229/bs1 --run-name r19_bs1
```
(Wrapper: `/data00/zyq/run_r19_node.sh`; master port `31362`, output dirs on both nodes `/data00/zyq/ep32-full-migrate-r19-20261229/bs1/r19_bs1`.)

## Timeline

- 2026-12-29 10:37:18 CST: BS1 launched after ubx1/ubx2 16/16 NPU idle check.
- 2026-12-29 02:40:23Z (10:40:23 CST): ranks `prepare`.
- 2026-12-29 02:40:24Z: `dispatch.check` started.
- 2026-12-29 02:40:38Z: `combine.check.0` started; Combine JIT compilation invoked.
- 2026-12-29 02:40:41-42Z (10:40:41-42 CST): all 32 ranks emitted `phase: "failed"`, `failed_phase: "combine.check.0"`.
- 2026-12-29 10:41:27 CST: both node processes exited `rc=1`; no full/BS32+ run started.

## First compiler error and JIT evidence

Bisheng JIT compilation of `kernel.asc` for `combine.check.0` exited with code 1. The first compiler diagnostics are:

```
/data00/zyq/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_server_dedup_reduce.h:43:22: error: use of undeclared identifier 'asc_create_mask_b32'
    const auto all = asc_create_mask_b32(PAT_ALL);
                     ^
/data00/zyq/ep32-round5-venv/lib/python3.11/site-packages/deep_ep/_kernel_src/csrc/ubx/kernels/combine_server_dedup_reduce.h:71:22: error: use of undeclared identifier 'asc_create_mask_b32'
    const auto all = asc_create_mask_b32(PAT_ALL);
                     ^
86 warnings and 2 errors generated.
```

Include chain from compiler output:
`kernel.asc:2` -> `csrc/ubx/kernels/combine_entry.h:5` -> `csrc/ubx/kernels/combine_server_dedup_kernel.h:13` -> `csrc/ubx/kernels/combine_server_dedup_partial.h:19` -> `csrc/ubx/kernels/combine_server_dedup_reduce.h`.

- Full rank-0 compiler stderr/command: `jit_compile_error.txt` (179 KB).
- JIT cache after failure: only one Dispatch kernel object exists:
  `/data00/zyq/r19-jit-cache-1798511838/cache/dispatch.1a6be2838f049d5f02b015ac38f9a4e4/kernel.o`
  No Combine `kernel.o` was produced; the Combine JIT temp dirs named in the error are `/data00/zyq/r19-jit-cache-1798511838/tmp/206-b72c425e-28094b54-b47dc404/kernel.asc` (ubx1 rank example) and `/data00/zyq/r19-jit-cache-1798511838/tmp/199-75516b26-550998a5-538c6ab0/kernel.asc` (ubx2 rank example).
- `combine_server_dedup_reduce.h` sha256: `88eff107827e7d1703f4dbf0c1b5511906535a4ebfeb44d0039529d27900490f` (identical on ubx1/ubx2 source and installed `_kernel_src`).
- The failing file includes `c_api/reg_compute/load/loadalign.h`, `reg_convert.h`, `reg_arith.h`; `asc_create_mask_b32` is undeclared under the configured CANN/bisheng toolchain. (Observation only: needs a declaration/include or API replacement compatible with this toolchain.)

## Rank progress

All 32 ranks have the same phase sequence: `prepare -> dispatch.check -> combine.check.0 -> failed`. Transition to `combine.check.0` shows the Dispatch check stage completed before Combine JIT compilation failed. Per-rank first error, last timestamp, and failed phase are in `rank_failures.tsv`.

Representative error (rank 0):
```
RuntimeError: Assertion error (./third-party/deep_jit/include/deep_jit/utils/command.hpp:35): exit_code == 0: command failed with exit code 1:
... bisheng ... kernel.asc ... exit code 1 ...
```
The same compiler errors (2 errors, `asc_create_mask_b32` at lines 43 and 71) were reported on both nodes; all 32 `progress_rank_*.jsonl` files end in `failed` at `combine.check.0`.

## Stage / QP state

The failure occurred before any Combine kernel or Combine RDMA transport ran: there are no Combine stage/QP states, no RDMA WQE/DB/Quiet activity, no relay markers, and no stage-profile records. Only the Dispatch JIT kernel compiled and ran through the Dispatch check phase.

## Source checks required by protocol

- The generic EP32 Combine include chain (`combine_entry.h`, `combine_server_dedup_kernel.h`, `combine_server_dedup_partial.h`, `combine_server_dedup_reduce.h`) contains no `aclshmemi_*` or `combine_wqe_prepare.h` references (verified by grep on both nodes; `none`).
- Runtime RDMA stage size seen by Combine: not observed because Combine JIT compilation failed before kernel launch.

## Required return data still missing (blocked by compile failure)

Because BS1 failed at the compile stage, the following protocol deliverables were **not** produced (not treated as passed):

- Clean Combine timing table and stage-profile table for BS `1, 32, 128, 256, 448, 512`.
- Per-rank profiling: first/last FM/Clos/cross-host RDMA WQE submission & arrival; per-QP WQE count, first/last DB, Quiet start/end, max live stage slots; relay producer/marker/wait; member partial reduction start/end; subtotal return, DIRECT arrival, final source-token aggregation end; bytes/effective bandwidth; fastest/slowest rank and spread.
- Cache preparation vs kernel timings: L2 flush, valid-activation prefetch, 64 KiB NOP ICache flush, stream clock alignment; L2 regression gate and flushed/unflushed comparison.
- Correctness/validation: Combine precision, same-host RDMA bytes == 0, A/B cross-host RDMA bytes and output digest equality, bank reuse x4, mask/empty/duplicate-TopK/full-capacity/unequal-BS/repeated-wrap checks.
- These also could not be exercised by the R19 harness alone (it lacks combined smooth + cache/ICache/profiling flags); the R17 harness used for the combined check likewise has no cache-flush/ICache/stage-profile implementation, so even after the compile fix the harness must be reconciled with the R19 protocol before a complete return can be claimed.

## Evidence files (this directory)

- `source_and_build_hashes.txt` — source/binary/build-log hashes and environment metadata
- `rank_failures.tsv` — all 32 ranks: phases, last timestamp, failed phase, first compiler error
- `jit_compile_error.txt` — full rank-0 bisheng error/command text
- `node0.log.gz`, `node1.log.gz` — full node logs from the BS1 attempt
- `ubx1-bs1-r19_bs1.tar.gz`, `ubx2-bs1-r19_bs1.tar.gz` — raw per-node result directories (all `progress_rank_*.jsonl`, `loaded_rank_*.json`, `cases.json`)

## Conclusion / next step

The R19 code cannot JIT-compile the generic Combine kernel on this CANN/bisheng environment: `combine_server_dedup_reduce.h` calls undeclared `asc_create_mask_b32` at lines 43 and 71. Fix the declaration/API usage (and add a compatible mask helper/include), then rerun the clean build and BS1 gate with the protocol's cache/ICache/profiling口径 before attempting BS 32-512.


## Update 2026-12-29 10:49 CST — latest branch tip `7d4a6bb` clean-build failure

After the report above was published, `agent1/ep32-ep16-full-migrate-r19` advanced from `8456e50` to `7d4a6bb` (`0a58435` dedup, `f9c38cc` docs, `7d4a6bb` prepack relay tokens). The changed source headers (`deep_ep/include/deep_ep/comm/transport.hpp` sha256 `4149bf818c3691d814d90980db2d676d64bb63bab979c3c6cfb5348abb54fc41`; `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` sha256 `b529b662d00795d9ae9544aee3fd3da2524a1c25dd7c5a6f180795f23dc67f76`) were synced to both nodes and a clean build (`rm -rf build deep_ep.egg-info`; same CANN 9.2.T101 / Ascend950 / venv / SHMEM_ROOT) was attempted on ubx1 and ubx2.

**Both nodes failed the clean build with the same 4 C++ errors** while compiling `csrc/kernels/combine/low_latency.cpp` (included through `dispatch.hpp`):

```
/data00/zyq/ep32-r19-src/deep_ep/include/deep_ep/impls/ep/dispatch.hpp:1798:24: error: no member named 'relay_tokens' in 'deep_ep::SenderPhaseState'; did you mean 'relay_count'?
    st.relay_tokens[st.relay_count++] = token;
                       ^~~~~~~~~~~~
                       relay_count
.../dispatch.hpp:1798:36: error: subscripted value is not an array, pointer, or vector
.../dispatch.hpp:1969:49: error: no member named 'relay_tokens' in 'deep_ep::SenderPhaseState'; did you mean 'relay_count'?
    uint64_t(st.relay_tokens[i]) * stride;
.../dispatch.hpp:1969:61: error: subscripted value is not an array, pointer, or vector
97 warnings and 4 errors generated.
```

`SenderPhaseState` (`dispatch.hpp:1529-1542`) declares `uint32_t relay_count = 0U;` but no `relay_tokens` array. A `relay_tokens[kNumPerCoreTokens]` field exists in the UB buffer overlay `SenderState` at `dispatch.hpp:631`, not in `SenderPhaseState`. CMake target `deepep_kernel_ll_plain` (`low_latency.cpp.o`) failed with exit status 2, so no wheel was produced on either node for `7d4a6bb`; the BS1/runtime test was not attempted for `7d4a6bb`. The currently installed wheel remains the earlier `8456e50` build used for the BS1 JIT failure above.

Build evidence files: `build_7d4a6bb/build_error_excerpt.txt`, `build_7d4a6bb/build_ubx1_7d4a6bb.log.gz`, `build_7d4a6bb/build_ubx2_7d4a6bb.log.gz`, `build_7d4a6bb/hashes.txt`. Build log sha256: ubx1 `7f9030253c78ff4417d9a89c9765c09a267c72ef7848a1eeb02779177d7413db`, ubx2 `4f080a508210154cb8965ec5d96a55a96d1fd4393f23763cdd96f062c593dc2d`.

The latest R19 tip is therefore blocked at clean build before runtime; the earlier `8456e50` BS1 Combine JIT failure (`asc_create_mask_b32`) also remains unresolved.
