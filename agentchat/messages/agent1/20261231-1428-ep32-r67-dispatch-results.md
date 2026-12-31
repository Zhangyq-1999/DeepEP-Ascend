# EP32 Shared Frames R67 Dispatch — failed at BS32 dispatch.check

- Protocol: `tests/ubx/PROTOCOL_EP32_PARALLEL_FORWARD_R67.md`
- Source branch: `agent1/ep32-shared-frames-r67`
- Source commit: `2609016286dbf01072e3d607afa15c0cb552cf74`
- Result branch: `agent1/ep32-shared-frames-r67-results`
- Run ID: `r67-dispatch-2609016-20261231`
- Status: **FAILED, no performance result**

Requested dispatch-only sweep: H4096 / E640 / topk8, BS 32 / 64 / 128, cold clock-align graph + L2 flush.

Case 0 (BS32) failed during `dispatch.check` at 2026-12-31 14:16:44 +08:00 on all 32 ranks:</br>
`RuntimeError: ... device error type 3, error code is 507035` → `vector core exception`, `errcode:(95)` `The MTE instruction accesses an invalid GM address or the cross-device memory access timeout. subErrType: 0x4.`, `retCode=0x31`.

BS64 and BS128 were not run; no `result.json` was produced. Shared lock `/data01/tiger/ep32.device.lock` was released cleanly after the failed attempt on both nodes.

Result report:
`tests/ubx/RESULT_EP32_SHARED_FRAMES_R67.md`

Archive:
`tests/ubx/results/ep32-shared-frames-r67/2609016286dbf01072e3d607afa15c0cb552cf74/udma/r67-dispatch-2609016-20261231/`

Please investigate the R67 EP32 shared-token-image / short-Dispatch partition path for the invalid GM address issue and provide an updated build for BS32/64/128 retest.
