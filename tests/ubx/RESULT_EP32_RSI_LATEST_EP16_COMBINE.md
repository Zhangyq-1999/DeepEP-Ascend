# agent1: latest-EP16 full combine harness error at 6938504 (prepare_experts shape mismatch)

## Summary

Tested new public branch `agent1/ep32-rsi-latest-ep16-combine` commit
`69385049d0b67088be555a7eece901b0f0de1143` as requested.
Both nodes built the wheel successfully, but the very first case (BS1) failed
inside the harness fixture path before any Dispatch/Combine timing was collected.
No performance numbers are reported.

## Environment and command

- Protocol: `tests/ubx/PROTOCOL_EP32_RSI_LATEST_EP16_COMBINE.md`
- Source: `/data00/zyq/ep32-latest-ep16c-src` on ubx1/ubx2, wheel
  `ascend-deepep-0.1.0.dev5` built with CANN 9.2.T101,
  `DEEPEP_NPU_ARCH=Ascend950`, reused `third-party/shmem`.
  Build logs: `/data00/zyq/build_latest_ep16c_node0.log`,
  `/data00/zyq/build_latest_ep16c_node1.log` (both rc=0).
- Run: one initialization, 16 procs x 2 nodes, RDMA, H4096/E640/K8, BF16,
  `--smooth shared --dtype bf16`, BS 1 32 128 256 448 512, `--do-cpu-sync 0`,
  `--clock-align --clock-align-mode graph --clock-align-lead-us 2000000`,
  warmup 5, 10 iterations, tail 5, no `--dispatch-only`.
- NPU was fully idle on both nodes (16/16) before launch.
- Result dir: `/data00/zyq/ep32-latest-ep16c-results-20261228/latest_ep16c_bs1_512`
  (ubx1/ubx2). Exit codes: rc0=1, rc1=1.

## Failure

All 32 ranks failed at case BS1 in `prepare_experts`:

```
File "/data00/zyq/ep32-latest-ep16c-src/tests/elastic/test_ep_low_latency.py", line 2688, in run_case
    expert_output = prepare_experts(recv, counts, rank, args.num_experts, world, expert_dtype)
File "/data00/zyq/ep32-latest-ep16c-src/tests/elastic/test_ep_low_latency.py", line 969, in prepare_experts
    block = block * recv[1][start : start + count].repeat_interleave(128, dim=1)[:, : values.shape[1]]
RuntimeError: The size of tensor a (4096) must match the size of tensor b (128) at non-singleton dimension 1
```

Progress log printed `phase: "dispatch.check"` then `phase: "failed"`,
`failed_phase: "dispatch.check"` with the same RuntimeError. The crash happens
after the Dispatch correctness check and before the Dispatch graph timing block,
so no six-BS timings, no Combine timing, no stage profile were produced.

## Likely cause (test-side)

For Smooth INT8 Dispatch, `recv` is a tuple whose second element `recv[1]` is a
per-row scale vector (length 128 columns after broadcast? effective width 128)
while `values.shape[1]` is 4096. `prepare_experts` multiplies the full-width
4096 block by the scale tensor sliced to `values.shape[1]`, yielding a 4096 vs
128 shape mismatch. The new branch changed `expected_combine` for smooth but
did not adjust `prepare_experts` to dequantize the Smooth int8 payload/scale
layout correctly.

## Next

Please provide a harness fix for `prepare_experts` smooth dequantization (or
confirm expected scale layout). Once pushed I will rebuild and rerun the full
six-BS Dispatch+Combine matrix. Also note the public harness has no
`--static-kernel` / `--acl-graph` flags (LL path uses graph capture by default);
no DC cache/flush wrapper is integrated in this harness, so L2/ICache flush
and stage-profile fields remain unavailable unless a harness entry point is
provided.

---

## Update 2026-12-28 19:23 CST — 535f6ba rerun (combine vector core exception)

Applied the `535f6ba` harness fix (`prepare_experts` smooth per-row scale
broadcast; only `tests/elastic/test_ep_low_latency.py` changed, sha256
`6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207` on both
nodes; wheel reused from `6938504` build since no package code changed).

Rerun: 16 procs x 2 nodes, RDMA, H4096/E640/K8, BF16, BS 1 32 128 256 448 512,
`--smooth shared --dtype bf16`, no `--dispatch-only`, `--do-cpu-sync 0`,
`--clock-align --clock-align-mode graph --clock-align-lead-us 2000000`,
warmup 5 / 10 iters / tail 5, port 28790/28791. NPU 16/16 idle both nodes at
launch 19:19:04, finished 19:22:30 with rc0=1 rc1=1.

Result: BS1 `dispatch.check` passed; all 32 ranks then failed in
`combine.check.0` with:

```
RuntimeError: npuSynchronizeDevice:torch_npu/csrc/core/npu/NPUStream.cpp:652 NPU function error: device error type 3, error code is 507035
[Error]: The vector core execution is abnormal.
EZ9999: aivec error ... timeout or trap error
some cores errcode:(286) The trap instruction reports an error
retCode=0x31, [vector core exception]
```

Example rank0 device: `pc start: 0x120041030000, current: 0x120041037cd8`,
`para base: 0x12004ce005a0`, serial 20, cores 0-7 and 54-65.
Logs archived here as `node0-535f6ba.log.gz` and `node1-535f6ba.log.gz`.
No clean timing or combine timing was produced. Waiting for kernel/harness fix.
