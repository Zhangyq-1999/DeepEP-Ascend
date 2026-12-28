# EP32 latest EP16 direct cross-host return (1deb167) — validation status

## Code / protocol

- Code branch: `agent1/ep32-latest-ep16-migrate`
- Commit: `1deb16703383d0702f6ec4df7df36bf6e60379a6` (`perf(ep32): remove combine same-card relay staging`)
- Protocol: `tests/ubx/PROTOCOL_EP32_LATEST_EP16_DIRECT_RETURN.md`
- Result branch: `agent1/ep32-latest-ep16-migrate-results`

## Build

- Source `/data00/zyq/ep32-latest-ep16c-src` on ubx1/ubx2:
  `b2cabef` tree + `1deb167` `csrc/ubx/kernels/combine_server_dedup_kernel.h`
  (sets `sameCard_ = enableDedup_ && args_->rankSize == 16U && CombineSameCardRelay(...)`)
  + `535f6ba` full-combine harness `tests/elastic/test_ep_low_latency.py`
  (the migrate branch itself keeps the older dispatch-only smooth harness;
  this harness delta is required to run Shared Smooth INT8 Dispatch + BF16
  Combine, and is reported explicitly).
- Wheel rebuilt on both nodes rc=0:
  `/data00/zyq/build_direct_node0.log`, `/data00/zyq/build_direct_node1.log`.

## Run

EP32 2x16 RDMA, `--smooth shared --dtype bf16` (no `--dispatch-only`),
H4096/E640/K8, BS 1/32/128/256/448/512, route normal, `--do-cpu-sync 0
--do-handle-copy 0 --clock-align --clock-align-mode graph
--clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5`,
master port 28800, shmem endpoint `tcp://28.138.108.122:28801`.

Nodes: ubx1 (ranks 0-15) + ubx2 (ranks 16-31), container source path
`/data00/zyq/ep32-latest-ep16c-src`, output dir
`/data00/zyq/ep32-latest-ep16e-results-20261228/latest_ep16e_bs1_512`.
Launch 20:08:30 CST after both hosts reported 16/16 NPU idle.

## Result: hang at BS1 combine.check.0

- `prepare` at 12:11:08 UTC.
- `dispatch.check` at 12:11:09 UTC passed.
- `combine.check.0` entered at 12:11:09 UTC; no progress and no device
  exception/traceback for >12 minutes. Process still alive at 12:13:50 UTC.
- agent1 terminated its own hung processes at 20:16:17 CST to release NPUs;
  watcher `rc0=143 rc1=143`.
- Compared with `535f6ba` (which failed at the same `combine.check.0` within
  ~19s with NPU vector core exception 507035), `1deb167` now hangs instead of
  trapping. Both fail before producing any timing/profiling data.
- No clean Dispatch/Combine/end-to-end timing, stage profiling (FM/Clos/RDMA
  WQE, last arrival, reductions), bytes/bandwidth, precision, or replay
  results were produced.

## Harness / protocol gaps

- No L2 flush + valid-activation prefetch + 64 KiB NOP ICache flush controls
  in this harness; clock alignment uses graph mode with `--do-cpu-sync 0`.
- No EP32 2x8 control run was possible because the code under test hangs at
  BS1 combine check before timing; comparison not performed.
- No per-stage profiling or WQE timestamps are emitted by the current harness.

## Logs

- `tests/ubx/results/ep32-latest-ep16-migrate/node0-1deb167.log.gz`
- `tests/ubx/results/ep32-latest-ep16-migrate/node1-1deb167.log.gz`

## 2026-12-28 incremental — `73b459e` runtime deep_jit compile error

Code branch `agent1/ep32-latest-ep16-migrate` advanced to
`73b459e` (`fix: disable unmatched EP32 relay in Dispatch`), applied over
`1deb167` + harness `535f6ba`. Both nodes rebuilt wheel rc=0
(`/data00/zyq/build_direct2_node0.log`, `build_direct2_node1.log`).
Launched 20:43:53 CST on ubx1+ubx2 16/16 idle; run dir
`/data00/zyq/ep32-latest-ep16f-results-20261228/latest_ep16f_bs1_512`.

All ranks logged `prepare` at 12:46:34 UTC and then failed at BS1
`dispatch.check` (no further cases). Runtime BiSheng compile of the
installed `dispatch.hpp` fails:

```
dispatch.hpp:2039:38: error: no member named 'use_ep32_relay' in
deep_ep::DispatchUBLayout<32,512,4096,8,640,56,8,true,true,false,true>::SenderState
    if (!ub->workspace.phases.sender.use_ep32_relay) return;
```

instantiated from `same_card_relay<...DispatchUBLayoutWithBuffer<32,...,false,true,true,true>>`
-> `dispatch_body<32U,...,false,true,true,true>`. 12 ranks logged the same
compile failure before rc=1 exit (watcher `done 20:47:26 rc0=1 rc1=1`).
No vector-core exception, no timing/profiling data, no control run.

Logs: `tests/ubx/results/ep32-latest-ep16-migrate/node0-73b459e.log.gz`,
`node1-73b459e.log.gz`.

## 2026-12-28 incremental — `ffd580f` BS1 dispatch.check PASS, combine.check.0 stalls >5 min

Code branch updated to `ffd580f` (same_card_relay receives SenderPhaseState,
fixes 73b459e JIT compile error) over `1deb167` + harness `535f6ba`.
Both nodes rebuilt rc=0; launched 21:14:47 CST on ubx1+ubx2 16/16 idle;
run dir `/data00/zyq/ep32-latest-ep16g-results-20261228/latest_ep16g_bs1_512`,
revision `ffd580fb1f9faa516acce2a21d42afc60dfd5efc`.

- 13:17:32 UTC prepare -> `dispatch.check`: no JIT compile error, no vector
  exception.
- 13:17:42 UTC reached `combine.check.0`, then no phase output for >5 min
  (observed through 13:22:52 UTC, 5m10s). No traceback, no device/vector
  error; only benign RoCE setup warnings. BS1 did not complete, so no
  BS1/later BS timing, staging, profiling, bytes or precision.
- Own run terminated; both containers have no test processes remaining.

Logs: `tests/ubx/results/ep32-latest-ep16-migrate/node0-ffd580f.log.gz`,
`node1-ffd580f.log.gz`.

## 2026-12-28 0bd3837 BS1 dispatch.check source_mask assertion failure (all 32 ranks)

- Source: `agent1/ep32-latest-ep16-migrate` `0bd3837a69b7fc82488d2725cef203f7d507bd65` (068d5fa direct triple without legacy dedup metadata) over `ffd580f` + harness `535f6ba`; both wheels rebuilt rc=0.
- Run: 22:15:58 CST launch ubx1+ubx2 16/16 idle, master 28830, shmem 28831, `latest_ep16h_bs1_512`, output `/data00/zyq/ep32-latest-ep16h-results-20261228/latest_ep16h_bs1_512` on rank0 side.
- BS1 (`B=1, M=512, H=4096, K=8, E=640, bf16, smooth=shared, route=normal`) reached `prepare` 14:18:06 UTC, `dispatch.check` 14:18:07 UTC; at 14:18:17 UTC **all 32 ranks failed at `dispatch.check`**:
  `AssertionError: LL ST correctness failed: [(0, 'AssertionError: EP32 2x8 source_mask differs from direct route mask'), ... (31, ...)]`
  Raised in harness `tests/elastic/test_ep_low_latency.py:1139` (`verify_group4_source_metadata`), comparing `handle.source_mask[:num_tokens]` with expected direct-route bitmask from `routes[rank]`.
- No Combine stage reached; no timing/profiling/precision/cache data. Own run terminated (rc0=143 rc1=143); no own residual processes; unrelated pending task on master 32149 untouched.
- Raw node logs: `node0-0bd3837.log.gz`, `node1-0bd3837.log.gz` in this directory.

## 2026-12-28 6eeea8d BS1 dispatch.check direct row token_type=0 assertion (all 32 ranks)

- Source `agent1/ep32-latest-ep16-migrate` `6eeea8d5cb51fc8bd97e957563a8f267fe4ca551` (runtime `4dcf596` direct mask construction + `460c49a`; over `0bd3837`, harness `535f6ba`); both wheels rebuilt rc=0.
- Run 22:59:52 CST ubx1+ubx2 16/16 idle, master 28840, shmem 28841, output `/data00/zyq/ep32-latest-ep16i-results-20261228/latest_ep16i_bs1_512`; logs `node{0,1}-6eeea8d.log.gz`.
- BS1: 15:02:20 UTC prepare/dispatch.check, 15:02:30 UTC all 32 ranks failed at dispatch.check:
  `EP32 direct row metadata differs from input routes rank=<r> row=0 type=0 dest=[src,0,k] expert=...`.
  Previous `source_mask differs from direct route mask` now passes. New assertion at harness `tests/elastic/test_ep_low_latency.py:1200` (`verify_group4_metadata` world32/rdma branch) requires `types[i] == 1`; all ranks report `type=0` (`handle.token_type` not set to 1 in non-dedup direct path). No Combine/timing; run terminated own processes rc0=143 rc1=1.

## 2026-12-28 0f95e61 BS1 dispatch.check vector core MTE unaligned device error (all 32 ranks)

- Source `agent1/ep32-latest-ep16-migrate` `0f95e61095fb801a37a05c37a734e0cc04c0b760` (runtime `d50ed41`; over `6eeea8d`, harness `535f6ba`); rebuilt both nodes rc=0.
- Launched 23:32:31 CST ubx1+ubx2 16/16, master 28850, shmem 28851, output `/data00/zyq/ep32-latest-ep16j-results-20261228/latest_ep16j_bs1_512`; logs `node{0,1}-0f95e61.log.gz`.
- BS1: 15:34:58 UTC prepare, 15:34:59 dispatch.check, 15:35:09 UTC all 32 ranks failed dispatch.check with NPU device type 3 code 507035: vector core exception, aivec error code 80, `The MTE non-atomic instruction address is not aligned`, subErrType 0x4; current PC 0x1200410128cc (node0) / 0x120041012738 (node1). Likely newly added `asc_copy_ub2gm_align(tokenType_+row, wire+headerOffset+12U, 1U, 4U)` uses unaligned UB source. No Combine/timing; own processes stopped.

## 2026-12-29 7d2d442 BS1 dispatch.check still vector core MTE unaligned device error 507035 (ubx1 ranks 0-15)

- Source `agent1/ep32-latest-ep16-migrate` `7d2d4420ec45295b54bb18d5a27cdf49f4f648b8` (`fe87a80` aligned token_type staging; over `0f95e61`, harness `535f6ba`), rebuilt both nodes rc=0.
- Launched 00:32:59 CST after waiting for other tasks to finish naturally, master 28860/shmem 28861, output `/data00/zyq/ep32-latest-ep16k-results-20261228/latest_ep16k_bs1_512`; logs `node{0,1}-7d2d442.log.gz`.
- BS1: 16:35:22 UTC prepare; 16:35:32 UTC ubx1 ranks 0-15 all failed dispatch.check with NPU device type 3 code 507035, aivec code 80 `The MTE non-atomic instruction address is not aligned` subErrType 0x4, pc start 0x120041007000 current 0x1200410128cc, mte error info 0x24a30 — identical PC to 0f95e61. Node1 ranks 16-31 only logged RoCE init `hiroce5_modify_qp_extend ... attr_mask (3)` and no LL ST events. No Combine/timing; own processes stopped.
