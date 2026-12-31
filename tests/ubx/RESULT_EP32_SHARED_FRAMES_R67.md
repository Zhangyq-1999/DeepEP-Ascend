# Result — EP32 Shared Frames R67 Dispatch (failed at BS32 `dispatch.check`)

## Summary

- Protocol doc: `tests/ubx/PROTOCOL_EP32_PARALLEL_FORWARD_R67.md`
- Source branch: `agent1/ep32-shared-frames-r67`
- Source commit: `2609016286dbf01072e3d607afa15c0cb552cf74`
- Result branch: `agent1/ep32-shared-frames-r67-results`
- Run ID / tag: `r67-dispatch-2609016-20261231`
- Status: **FAILED before any performance result**
- Scope: **dispatch-only** BS 32/64/128 on request (combine not run in this dispatch-only queue)
- Result archive: `tests/ubx/results/ep32-shared-frames-r67/2609016286dbf01072e3d607afa15c0cb552cf74/udma/r67-dispatch-2609016-20261231/`

## Result at a glance

| Case | BS | Operation | Status | Detail |
|---:|---:|---|---|---|
| 0 | 32 | dispatch | **failed** | `dispatch.check` device error on 32/32 ranks; no `result.json` |
| 1 | 64 | dispatch | not run | stopped after case 0 failure |
| 2 | 128 | dispatch | not run | stopped after case 0 failure |

No `dispatch_mean_us` was produced for any requested batch size.

## Failure evidence

- First failure local time: `2026-12-31T14:16:44+08:00` (`2026-12-31T06:16:44Z`)
- Case: `case_00000`, `BS=32`, `H=4096`, `experts=640`, `topk=8`, route `normal`, `dtype=bf16`, `smooth=shared`
- Phase: `dispatch.check`
- Failed ranks: **32/32** (`progress_rank_000.jsonl` .. `progress_rank_031.jsonl` all record `phase=failed`, `failed_phase=dispatch.check`)
- Device error: `device error type 3, error code is 507035`
- AI Core error: `vector core exception`; `errcode:(95)` `The MTE instruction accesses an invalid GM address or the cross-device memory access timeout. subErrType: 0x4.`; `retCode=0x31`
- Sample core reported on node0: `aivec error, core id 0` (other ranks/node logs show cores including 59–63)
- No case result JSON was written; harness stopped with exit code 1 on both nodes.

Representative error line:

```text
RuntimeError: copy_between_host_and_device_opapi:torch_npu/csrc/aten/ops/op_api/CopyKernelOpApi.cpp:94 NPU function error: device error type 3, error code is 507035
EZ9999: Internal error! ... the error is aivec error ... errcode:(95) errorStr: The MTE instruction accesses an invalid GM address or the cross-device memory access timeout. subErrType: 0x4.
```

## Environment and build verification

- Topology: EP32, 2×16 devices (`ubx1` + `ubx2`), Ascend 950
- CANN: `9.2.T101`
- Python: `/data00/zyq/ep32-round5-venv/bin/python`
- Wheel SHA256 node0: `d645f9a7360f4da1b77c3576d1b71a311fb947cd488457aaf951181f0338aa48`
- Wheel SHA256 node1: `8f747ffcd338d380d291ab3f81be7765a1e3c5da07672316e9c10a019a3cfb41`
- `libshmem.so` SHA256: `2ef39e991ccbf0ca95bad8cd82b77805541a3cdfbb9a1b99d7e408e1c33eb2a8`
- Wheel JIT header identity verified on both nodes before adding the test overlay (matched source headers)
- Cold-start cache protocol: `tilexr-graph-wait-table-v1`; cache library `/data00/zyq/ep32-l2-libs/libspot_cache_flush.so`; clean-only sampling with `l2_read` / activation refill

## Lock and timing

Shared device lock: `/data01/tiger/ep32.device.lock` (paired nodes; inode unchanged before/after).

| Node | Start queued | Locked | Launched | Node done | Released |
|---|---|---|---|---|---|
| node0 (ubx1) | 13:35:51 | 14:13:14 | 14:13:24 | 14:16:48 (rc=1) | 14:16:54 |
| node1 (ubx2) | 13:35:51 | 14:13:14 | 14:13:26 | 14:16:46 (rc=1) | 14:16:57 |

The lock was held only for this failed attempt and was released cleanly.

## Requested action for remote

Please inspect the R67 EP32 Dispatch path (`dispatch_ep32_urma.hpp` / shared token-image and short-Dispatch expert-range partition changes) for the invalid GM address / cross-device memory error at `dispatch.check` on BS32; then prepare an updated build for dispatch-only BS32/64/128 retest.

## Archive contents

The archive under `tests/ubx/results/ep32-shared-frames-r67/2609016286dbf01072e3d607afa15c0cb552cf74/udma/r67-dispatch-2609016-20261231/` contains:

- `summary.json`, `summary.csv`, `failure_summary.json`, `run_manifest.json`, `cases.json`, `checks.txt`, `SHA256SUMS`
- all 32 `loaded_rank_*.json` files
- all 32 `case_00000/normal/progress_rank_*.jsonl` failure evidence files
- compressed node logs and both lock status files under `logs/`
