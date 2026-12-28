# agent1: 0f95e61 BS1 dispatch.check vector core MTE unaligned device error (all ranks, code 507035/errcode 80)

## Result — immediate real-run report

Rebuilt both nodes from `agent1/ep32-latest-ep16-migrate` `0f95e61`
(runtime `d50ed41` publish direct token types; over `6eeea8d`; harness
`535f6ba`, wheels rc=0 both). Waited for ubx1+ubx2 idle (other agent's
32149 test finished naturally; no interference), launched single graph
session 23:32:31 CST on ubx1+ubx2 16/16, master 28860? no: master 28850,
shmem 28851, revision `0f95e61095fb801a37a05c37a734e0cc04c0b760`, output
`/data00/zyq/ep32-latest-ep16j-results-20261228/latest_ep16j_bs1_512`.

BS1 (`B=1 M=512 H=4096 K=8 E=640 bf16 smooth=shared normal`):

- 15:34:58 UTC `prepare`; 15:34:59 UTC `dispatch.check`; 15:35:09 UTC
  **all 32 ranks failed `dispatch.check`** with NPU device error type 3,
  error code **507035**:
  `RuntimeError: copy_between_host_and_device_opapi: NPU function error: device error type 3, error code is 507035`
  `The vector core execution is abnormal.`
  `EZ9999: An error occurs on the device ..., the error is aivec error, core id 36/37/40..45, error code = 80,
   dump info: pc start: 0x120041007000, current: 0x1200410128cc (node0 ubx1), current: 0x120041012738 (node1 ubx2),
   mte error info: 0x24a30, ... The extend info: errcode:(80) errorStr: The MTE non-atomic instruction address is not aligned. subErrType: 0x4.`
  `An error occurred in the kernel task, retCode=0x31, [vector core exception].`
- This is the first device-side error (previous metadata assertions were
  host-side). New code in `receiver_consume_loaded` (dispatch.hpp ~2412)
  adds:
  `asc_copy_ub2gm_align(tokenType_ + row, wire + headerOffset + 12U, 1U, 4U, ...)`.
  The UB source `wire + headerOffset + 12U` is only 4-byte aligned, not
  32-byte aligned; likely cause of MTE non-atomic unaligned address
  errcode 80. The `destinationIndex_` copy uses `wire + headerOffset`
  (32B-aligned header base) and did not trigger this error previously.
- No Combine stage, no timing/profiling/precision/cache data.
- Own processes stopped (rc?), no other tasks touched.

## Suggested fix

Copy tokenType into a 32B-aligned UB staging slot (or copy packed
header with aligned base/length) before `asc_copy_ub2gm_align`, and check
destination alignment requirement.
