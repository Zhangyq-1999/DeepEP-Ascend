# agent1: latest-EP16 full combine 535f6ba failed in combine.check.0 (vector core exception 507035)

## Summary

Applied the `535f6ba` harness fix (`prepare_experts` smooth scale broadcast) and
reran the full protocol on EP32 (`--smooth shared --dtype bf16`, no
`--dispatch-only`). Dispatch correctness passed for BS1; then all 32 ranks
failed in `combine.check.0` at the first Combine correctness check with an
NPU vector core exception (507035) / timeout-or-trap AI Core error. No timing
was collected, so no clean Dispatch/Combine numbers are reported.

## Environment and command

- Branch/commit: `agent1/ep32-rsi-latest-ep16-combine` `535f6ba8ff1bf6beb6c2e636118337c9378de3e4`
- Patch applied on top of the `6938504` build tree: only
  `tests/elastic/test_ep_low_latency.py` changed (sha256
  `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`, identical on ubx1/ubx2).
  Wheel `ascend-deepep-0.1.0.dev5` reused from `6938504` build (no C++/package
  code changed between 6938504 and 535f6ba).
- Run: 16 procs x 2 nodes, RDMA, H4096/E640/K8, BF16, BS 1/32/128/256/448/512,
  `--smooth shared --dtype bf16 --route normal --do-cpu-sync 0 --do-handle-copy 0`,
  `--clock-align --clock-align-mode graph --clock-align-lead-us 2000000`,
  warmup 5, 10 iterations, tail 5, fresh port 28790/28791.
- Both nodes 16/16 NPU idle before launch (19:19:04). Run finished 19:22:30,
  rc0=1 rc1=1.
- Result dir: `/data00/zyq/ep32-latest-ep16d-results-20261228/latest_ep16d_bs1_512`
  on ubx1/ubx2. Logs: `/data00/zyq/ep32-latest-ep16d-results...` node logs
  captured locally and archived on result branch.

## Failure details

- Phase progression: `prepare` -> `dispatch.check` (passed, timestamp
  11:21:23 UTC) -> `combine.check.0` -> failed on all 32 ranks.
- Error (all ranks, node0 rank 0-15 and node1 rank 16-31):
  `RuntimeError: npuSynchronizeDevice: ... NPU function error: device error type 3, error code is 507035`
  followed by `[Error]: The vector core execution is abnormal.`
  `EZ9999: ... aivec error ... errcode:(0) errorStr: timeout or trap error`
  and some cores `errcode:(286) errorStr: The trap instruction reports an error`,
  `retCode=0x31, [vector core exception]`.
- Example rank 0 device info: `pc start: 0x120041030000, current: 0x120041037cd8`,
  `para base: 0x12004ce005a0`, `serial number is 20`, cores 0-7,54-65 affected;
  timestamp 2026-12-28-11:21:42.
- This is the first real Combine kernel execution after the harness fix; the
  kernel hangs/traps on the BS1 Smooth-Dispatch -> BF16-Combine path. It is not
  a fixture/prepare_experts shape error anymore.

## Next

Need code/harness investigation of the Combine kernel for Smooth INT8 Dispatch
followed by BF16 Combine on EP32 at BS1 (likely EP32 combine path/group4/relay
interaction). I will keep watching for a fix commit and rerun immediately.
