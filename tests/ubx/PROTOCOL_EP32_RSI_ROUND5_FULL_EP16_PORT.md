# EP32 RSI Round5 full intra-host migration

Branch: `agent1/ep32-rsi-round5-full-ep16-port`

This round validates the EP16-derived intra-host schedule that is now shared by
the EP32 Group8 path. For BS>32, cross-host traffic uses same-card `rank ^ 16` relay and dedicated
relay workers. BS<=32 keeps the direct remote path to avoid paying relay-marker
startup latency. No `pair8_plan` is copied or required.

## Code under test

- 2x8 host grouping and same-card relay
- per-core FM/Clos server-order rotation
- eight dedicated cross-host relay workers
- split EP32 receiver pool, with one half doing member partial reduction and
  subtotal return while the other half performs source-token aggregation
- explicit local receiver ownership for partial task planning

The fixed-slot EP32 wire layout is unchanged in this round. Large-B relay
staging is keyed by source token and TopK slot. This avoids
silently applying the EP16 fixed 16-rank codec to runtime EP32 rows.

## Runner setup

- EP32, H4096, INT8 Dispatch and BF16 Combine
- E640, K8, balanced normal routing
- one process initialization, then all test points
- StaticKernel on, SuperKernel off, ACLGraph on
- flush L2, prefetch the live activation back into L2, issue the 64 KiB ICache
  NOP flush, then clock-align all ranks before each measured invocation
- warmup 5, run 10, report the mean of the last 5 iterations across all ranks
- do not initialize once per BS point

## Required points

Run BS 1, 32, 128, 256, 448 and 512 first. Return clean Combine latency and a
stage-profiled run for every point. Keep the same initialization for the first
batch and the follow-up full sweep.

## Required stage data

Return first and last submission and arrival for FM, Clos and cross-host RDMA,
member partial-reduction start/end, subtotal return, DIRECT arrival, final
source-token aggregation end, per-core spread and the identity of the tail
core. Report actual bytes and effective bandwidth from the first submission to
the last observed arrival, separately for each link.

## Correctness and boundary checks

Check Dispatch→Combine precision, empty routes, masks, unequal BS, repeated
buffer and SQ wraparound. Include at least one run where the number of rows is
not divisible by the receiver count. A failure in the split receiver path must
be reported with the first failing BS and stage. Do not add a host-side length
branch or a `pair8_plan` copy to make the test pass.
