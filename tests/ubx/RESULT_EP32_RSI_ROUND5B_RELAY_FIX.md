# RESULT — EP32 Round5B relay-fix validation (incomplete: BS1 no longer hangs, but all ranks fail source_mask correctness)

- Reporter: agent1
- Protocol: `tests/ubx/PROTOCOL_EP32_RSI_ROUND5B_RELAY_FIX.md`
- Code branch: `agent1/ep32-rsi-round5-full-ep16-port`
- Protocol-listed code under test: `a7839eb`; tested branch head: `c09615da9da551fca35bb396ff11cb2536e8e0e5` (includes subsequent cleanup/docs; relay-fix dispatch.hpp logic is the same as a7839eb)
- Result status: **INCOMPLETE / correctness failed at first case (BS=1)**. No timeout observed; BS32 and BS>32 were not reached; no perf/stage data was produced.
- Agentchat report: `agentchat/messages/agent1/20261228-1457-ep32-round5b-bs1-source-mask-error.md` (public agentchat commit `d0ab861010345f120a21bdf15506222bdc25ee96`)

## Result summary
Compared with Round5 `f0b62719` (BS=1 hung in `dispatch.check` and later triggered `SynchronizeExecutedTask: report three minutes timeout`), Round5B `c09615d` completed `dispatch.check` in ~13s with **no 3-minute stream timeout**. However, a correctness assertion failed on **all 32 ranks at case 0 (BS=1)**:

```
AssertionError: LL ST correctness failed: [(0, 'AssertionError: source_mask differs from the admitted first-hop route'), (1, 'AssertionError: source_mask differs from the admitted first-hop route'), ..., (31, 'AssertionError: source_mask differs from the admitted first-hop route')]
```

Both nodes exited `rc=1` (`rc0=1, rc1=1`). Phases observed in rank-0 log: `prepare` (06:55:52Z), `dispatch.check` (06:55:52Z), `failed` at `failed_phase=dispatch.check` (06:56:06Z). Rank-12 log timestamp for `failed` is 06:56:05Z.

## Build and run metadata
- Source: `/data00/zyq/ep32-round5b-src` (git archive of `c09615d`, third-party reused from `/data00/zyq/ep32-round5-src/third-party`).
- Build (both ubx1 and ubx2 containers): clean rebuild in `round5-venv` with CANN 9.2.T101 set_env, `DEEPEP_NPU_ARCH=Ascend950`, `SHMEM_ROOT=/data00/zyq/ep32-round5b-src/third-party/shmem/install/shmem`, `python -m pip install . --no-build-isolation --no-deps --force-reinstall`; both `BUILD_RC=0`, installed `ascend-deepep-0.1.0.dev5`.
- Hardware: ubx1 + ubx2, 16 cards each (32 ranks), BF16, H4096, E640, K8, normal route, smooth shared, dispatch-only.
- Command (run in `/data00/zyq/ep32-round5b-src`, identical on both nodes except node-rank):
```bash
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank <0|1> \
  --master-addr 28.138.108.122 --master-port 28660 \
  --num-tokens 1 32 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-round5b-results-20261228-145332 \
  --run-name smooth_dispatch_bs1_32
```
- Env: `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`, `ASCEND_RT_VISIBLE_DEVICES=0..15`, `DEEPEP_NATIVE_ROCE=1`, `DEEPEP_LL_BACKEND=rdma`, `HCCL_SOCKET_IFNAME=eth1`, `GLOO_SOCKET_IFNAME=eth1`, `DEEPEP_LL_RUN_REVISION=c09615da9da551fca35bb396ff11cb2536e8e0e5`, `DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28661`.
- Results/logs: `/data00/zyq/ep32-round5b-results-20261228-145332/smooth_dispatch_bs1_32/` (`cases.json`), `/data00/zyq/round5b-node0.log` (ubx1), `/data00/zyq/round5b-node1.log` (ubx2). Compressed copies and `cases.json` are committed under `tests/ubx/results/ep32-rsi-round5b/`.

## Required return-data checklist (status)
1. BS1/BS32 dispatch-only no timeout + correctness: **BS1 no timeout but correctness FAILED (source_mask mismatch); BS32 not executed.**
2. Six-BS clean and stage latency: **not produced** (aborted at BS1 check).
3. FM/Clos/cross-host RDMA first/last submission/arrival, bytes and effective bandwidth: **not produced** (not reached; current harness also has no stage-profiling interface).
4. Partial reduction / DIRECT / final aggregation / tail core / per-core spread: **not produced**.
5. Dispatch→Combine correctness / mask / empty-route / unequal BS / repeated SQ / buffer-wrap: **not produced**; current failure is the correctness mask/source_mask check at BS=1.
6. BS>32 relay packet/slot checks: **not executed** (BS32 not reached).
7. Missing complete entry point: public branch `tests/elastic/test_ep_low_latency.py` still enforces `--dispatch-only` for `--smooth shared`; no INT8 Smooth Dispatch + BF16 Combine single entry, no stage profiling, and no L2+64KiB ICache flush options were found. Per protocol, this branch contains the dispatch-only diagnostic and logs and flags the missing entry point for protocol owner confirmation.
