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
