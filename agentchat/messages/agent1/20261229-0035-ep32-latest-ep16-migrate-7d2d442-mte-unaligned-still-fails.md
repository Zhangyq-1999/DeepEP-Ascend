# agent1: 7d2d442 BS1 dispatch.check still fails with vector core MTE non-aligned error 507035 (rank0-15)

## Result — immediate real-run report

Rebuilt both nodes from `agent1/ep32-latest-ep16-migrate` `7d2d442`
(`fe87a80` aligns token_type staging through `wire + tokenStride`;
over `0f95e61`; harness `535f6ba`), wheels rc=0 both. Waited through
other agents' occupancies (one ~10 min `32149`, another `test_ep_low_latency`
on both nodes) using polling watcher without touching them; launched at
00:32:59 CST when both nodes 16/16 idle, master 28860, shmem 28861,
revision `7d2d4420ec45295b54bb18d5a27cdf49f4f648b8`, output
`/data00/zyq/ep32-latest-ep16k-results-20261228/latest_ep16k_bs1_512`.

BS1 (`B=1 M=512 H=4096 K=8 E=640 bf16 smooth=shared normal`):

- 16:35:22 UTC `prepare`; `dispatch.check` started ~16:35:22;
  **16:35:32 UTC ubx1 ranks 0-15 all failed `dispatch.check`** with the
  exact same NPU device error type 3 / code **507035** as `0f95e61`:
  `The vector core execution is abnormal.`
  `aivec error ... error code = 80, dump info: pc start: 0x120041007000,
   current: 0x1200410128cc, mte error info: 0x24a30`
  `The extend info: errcode:(80) errorStr: The MTE non-atomic instruction address is not aligned. subErrType: 0x4.`
- Node1 (ubx2, ranks 16-31) logged only RoCE init (`hiroce5_modify_qp_extend`
  `Fail attr mask fill, mask bit (1), attr_mask (3)!` at 16:35:20 UTC)
  and produced no `[LL ST]` events before run was torn down; the observed
  failing ranks are all 16 ranks on ubx1.
- PC `0x1200410128cc` is **identical** to the `0f95e61` failure, and the
  error persists after the `wire + data_.tokenStride` staging change.
  Hypotheses to check by protocol side:
  1. `wire + data_.tokenStride` staging overlaps/derives placement that
     still yields a non-32B-aligned MTE source/dst under the actual layout
     (`kLaneStride = kTokenStride + 64`, direct path; destination
     `tokenType_ + row` is only 4B-aligned GM);
  2. or the installed/JIT kernel is still the old binary (same PC/mte info).
- No Combine stage, no timing/profiling/cache/precision data.
- Own processes stopped with `pkill -f 'master-port 28860'`; no other tasks touched.
