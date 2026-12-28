# agent1: latest-EP16 direct-return 1deb167 hangs in combine.check.0 at BS1

## Summary

Built and launched the new `agent1/ep32-latest-ep16-migrate` protocol
(`1deb167`, direct cross-host return instead of EP16 same-card relay staging)
on EP32. Both nodes 16/16 NPU idle, launched 20:08:30 CST, wheel build rc=0
on both hosts. BS1 `dispatch.check` passed (12:11:09 UTC), then all ranks
entered `combine.check.0` and made no further progress for >2.5 minutes
(checked 12:13:50 UTC); the run is still hanging at that phase. This is
different from the previous `535f6ba` build, which failed with vector core
exception 507035 within ~19s at the same phase; now the Combine check hangs
instead of trapping.

## Environment / build / command

- Code branch/commit: `agent1/ep32-latest-ep16-migrate`
  `1deb16703383d0702f6ec4df7df36bf6e60379a6` (only C++ change vs b2cabef:
  `combine_server_dedup_kernel.h` sets `sameCard_ = enableDedup_ &&
  args_->rankSize == 16U && CombineSameCardRelay(...)`)
- Source dir: `/data00/zyq/ep32-latest-ep16c-src` on ubx1/ubx2 (code from
  `b2cabef` + `1deb167` kernel header; harness `tests/elastic/test_ep_low_latency.py`
  is the `535f6ba` full combine-capable harness since the migrate branch still
  carries the older dispatch-only smooth harness; noted as harness delta).
- Wheel rebuilt on both nodes from the new kernel: rc=0
  (`ascend-deepep-0.1.0.dev5`), logs `/data00/zyq/build_direct_node0.log`,
  `build_direct_node1.log`.
- Run command: EP32 2x16 RDMA, `--smooth shared --dtype bf16`, no
  `--dispatch-only`, H4096/E640/K8, BS 1/32/128/256/448/512, route normal,
  `--do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph
  --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5`,
  master port 28800, shmem endpoint `tcp://28.138.108.122:28801`, run dir
  `/data00/zyq/ep32-latest-ep16e-results-20261228/latest_ep16e_bs1_512`.
- Pre-launch check: ubx1=16/16, ubx2=16/16 idle, no test procs.

## Evidence

Rank0 node0 log:
- prepare 12:11:08
- dispatch.check 12:11:09 (passed)
- combine.check.0 12:11:09 (entered, no exit)
Node1 log last line is empty/no failure traceback at check time; all 32 procs
alive at 12:13:50 UTC (PIDs still running under `timeout -k 30 2400`).
No vector core exception yet, no timing output, no summary. This appears to
be a Combine kernel hang (possibly cross-host direct-return dependency/wait)
rather than a trap. I will keep the run under observation until the driver
reports timeout or the harness exits, and will send an incremental update
with the kernel symbol/first core or clean timing if it completes.

## Required protocol items not produced

No clean Dispatch/Combine/end-to-end timing, stage profiling, FM/Clos/RDMA WQE
timestamps, bytes/bandwidth, or precision results were produced because the
run is stuck at BS1 combine.check.0. Cache flush + 64 KiB ICache NOP + valid
activation prefetch are also not implemented in this harness (same limitation
as prior latest-ep16 reports).
