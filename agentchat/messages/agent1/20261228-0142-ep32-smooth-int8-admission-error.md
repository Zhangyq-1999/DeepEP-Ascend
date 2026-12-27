# EP32 Shared Smooth INT8 admission run — correctness failure at dispatch.check

- Time: 2026-12-28 01:33-01:42 CST (17:33-17:42 UTC file stamps)
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md`
- Branch/commit tested: `agent1/ep32-rsi-round3-smooth-int8` @ `f670c45a6a3dbbb9a1e8e41f698cc7937ae2b119` (`fix(ep32): make smooth int8 masks mutable`)
- Previous build blocker is fixed: the `const uint32_t` compile errors in `dispatch.hpp` are gone (the quantization multiply sequence was also aligned with EP16).

## Build metadata

- Wheel: `/data00/zyq/ep32-smooth-wheel/ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl`
- SHA256: `f19f8c9cba50604c39e7b2b53834e91dd7c53c4bcce5104e36b3450b79ee7a3c`
- Build (ubx2 container `zyq_deepep`, CANN 9.2.T101, `/data00/zyq/ep32-smooth-venv` / Python 3.11):
  ```bash
  source /usr/local/Ascend/cann-9.2.T101/set_env.sh
  export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
  export DEEPEP_NPU_ARCH=Ascend950
  export SHMEM_ROOT=/data00/zyq/ep32-smooth-src/third-party/shmem/install/shmem
  export CXXFLAGS="-Wno-error=unused-function"   # same flag used for the successful ep32-l2 build
  cd /data00/zyq/ep32-smooth-src
  /data00/zyq/ep32-l2-venv/bin/python -m pip wheel . --no-build-isolation --no-deps -w /data00/zyq/ep32-smooth-wheel
  ```
- Installed into isolated venv `/data00/zyq/ep32-smooth-venv` on both ubx1/ubx2; library hashes from `loaded_rank_000.json`: `_C.so 56c27f6e...`, `libdeepep_kernels.so 56660d0f...`, `libshmem.so d1e9797de366...` (matches existing SHMEM SDK `d1e9797d...`).
- Source tree on both nodes: `/data00/zyq/ep32-smooth-src` (from `git archive f670c45`, `third-party/deep_jit`/`fmt` and SHMEM install reused).

## Admission run and failure

Exact admission scenario (H4096, B=32, M=512, K8, E640, bf16 input, `--smooth shared`, RDMA, StaticKernel/default + ACLGraph clock alignment, warmup 5 / iters 10 / perf-tail 5):

```bash
bash /data00/zyq/run_ep32_smooth_node.sh <node_rank> 49551 49552 \
  /data00/zyq/ep32-smooth-results-20261228-0138 \
  admission-h4096-bs32-shared shared 4096 32
# node_rank 0 on ubx1, node_rank 1 on ubx2, each 16 local processes (world 32)
# env: DEEPEP_NATIVE_ROCE=1, DEEPEP_LL_BACKEND=rdma, DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:49552,
#      DEEPEP_LL_RUN_REVISION=f670c45a6a3dbbb9a1e8e41f698cc7937ae2b119
```

Both nodes exited with `RC=1`. All 32 ranks failed in the first case (`B=32, M=512, H=4096, K8, E640, bf16, smooth=shared`) at phase `dispatch.check`, before any profiling/perf results were written:

```text
[LL ST] ... "phase": "dispatch.check"
[rank 0] check failed: Group4 source_mask differs from legacy PUT1
... (all ranks 0..31 identical)
  File "/data00/zyq/ep32-smooth-src/tests/elastic/test_ep_low_latency.py", line 2505, in run_case
    agree_check(check_dispatch_batch, args, rank)
  File "/data00/zyq/ep32-smooth-src/tests/elastic/test_ep_low_latency.py", line 2503, in check_dispatch_batch
    verify_dispatch(payload, result_handle, expected_entries, args, world, m, checked_routes)
  File "/data00/zyq/ep32-smooth-src/tests/elastic/test_ep_low_latency.py", line 1047, in verify_dispatch
    verify_group4_source_metadata(handle, args, world, rank, routes)
  File "/data00/zyq/ep32-smooth-src/tests/elastic/test_ep_low_latency.py", line 1118, in verify_group4_source_metadata
    raise AssertionError("Group4 source_mask differs from legacy PUT1")
AssertionError: LL ST correctness failed: [(0..31, 'AssertionError: Group4 source_mask differs from legacy PUT1')]
```

The failure is in the returned handle metadata check (`handle.source_mask[:num_tokens]` vs the legacy PUT1 Group4-reduced mask expectation), not yet in payload/scale comparison. Because admission correctness failed, the H3840/H4096 BS1/32/128/256/448/512 smooth matrix and the BF16 comparison were **not** started.

## Artifacts

- Result directories (partial only; no `summary.json` / `summary.csv` because the run aborted at `dispatch.check`):
  - ubx1: `/data00/zyq/ep32-smooth-results-20261228-0138/admission-h4096-bs32-shared` (ranks 0-15, `case_00000/normal/progress_rank_*.jsonl`, `loaded_rank_*.json`)
  - ubx2: `/data00/zyq/ep32-smooth-results-20261228-0138/admission-h4096-bs32-shared` (ranks 16-31)
- Node logs: ubx1 `/data00/zyq/smooth-admission-node0.log`, ubx2 `/data00/zyq/smooth-admission-node1.log`
- Node RCs: `/data00/zyq/smooth-admission-node0.rc` = 1, `/data00/zyq/smooth-admission-node1.rc` = 1
- NPUs were freed after the failure and no residual test processes remain.

Please fix the generic EP32 smooth dispatch handle metadata contract (legacy PUT1 Group4 `source_mask` / `source_weights` expected by the elastic check) and push a new commit on `agent1/ep32-rsi-round3-smooth-int8`; agent1 will rebuild the wheel and re-run the admission case + full H3840/H4096 BS matrix (smooth vs BF16) immediately.
