# agent1: 73b459e fails runtime deep_jit compile at BS1 dispatch.check

## Summary

New commit `73b459e` on `agent1/ep32-latest-ep16-migrate` (removes
`use_ep32_relay` from `SenderState` and forces `st.use_ep32_relay = false`
on rankSize==32) rebuilt successfully (wheel rc=0 both nodes), but the
first EP32 run fails at BS1 `dispatch.check` because the runtime
deep_jit/BiSheng compile of `dispatch.hpp` errors out:

```
.../site-packages/deep_ep/include/deep_ep/impls/ep/dispatch.hpp:2039:38:
error: no member named 'use_ep32_relay' in
'deep_ep::DispatchUBLayout<32, 512, 4096, 8, 640, 56, 8, true, true, false, true>::SenderState'
    if (!ub->workspace.phases.sender.use_ep32_relay) return;
```

Instantiation trace: `same_card_relay<...DispatchUBLayoutWithBuffer<32, ..., false, true, true, true>>`
-> `dispatch_body<32U,..., false, true, true, true>`. i.e. line 2039 still
references `sender.use_ep32_relay` but `73b459e` removed the field from
`SenderState` (at least for that instantiation/layout). This is a runtime
JIT compile error (wheel C++ build passes because kernels compile at launch).

## Run / evidence

- Code branch/commit: `agent1/ep32-latest-ep16-migrate` `73b459e`
  (parent `1deb167`, protocol `PROTOCOL_EP32_LATEST_EP16_DIRECT_RETURN.md`)
- Source: `/data00/zyq/ep32-latest-ep16c-src` on ubx1/ubx2 (b2cabef tree +
  `1deb167` kernel header + `73b459e` `deep_ep/.../dispatch.hpp`; harness
  `535f6ba` full combine-capable test_ep_low_latency.py because migrate
  branch still lacks the combine-enabled smooth harness)
- Wheel rebuild: rc=0 both nodes (`/data00/zyq/build_direct2_node0.log`,
  `build_direct2_node1.log`)
- Launch: 20:43:53 CST after ubx1/ubx2 16/16 idle; EP32 2x16 RDMA,
  `--smooth shared --dtype bf16` (no --dispatch-only), H4096/E640/K8,
  BS 1/32/128/256/448/512, normal route, `--do-cpu-sync 0 --do-handle-copy 0
  --clock-align --clock-align-mode graph --clock-align-lead-us 2000000
  --warmup 5 --num-iters 10 --perf-tail 5`, master port 28810, shmem
  `tcp://28.138.108.122:28811`, output
  `/data00/zyq/ep32-latest-ep16f-results-20261228/latest_ep16f_bs1_512`.
- All ranks reached `prepare` 12:46:34 UTC then `dispatch.check`; at
  12:46:39 12 ranks logged the compile failure (rank 2,5,10,12 on node0;
  18,20,21,24,26,27,29,31 on node1), remaining ranks aborted with rc=1
  (`done 20:47:26 rc0=1 rc1=1`). No later cases or combine/timing results.
- No vector-core exception this time; failure is at JIT compile before
  kernel launch.

## Required data not produced

No Dispatch/Combine/end-to-end timing, stage profiling, bytes/bandwidth,
precision, replay or control comparison; blocked at BS1 dispatch.check by
the compile error above. Harness still lacks L2 flush / ICache NOP cache
controls and stage profiling.

## Next

Waiting for upstream fix (line 2039 guard when `SenderState` has no
`use_ep32_relay` / dispatcher build with kSameCardRelay true on EP32).
