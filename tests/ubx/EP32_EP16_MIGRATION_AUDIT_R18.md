# EP32 and latest EP16 migration audit R18

Compared against `perf/ep16-combine-triples` at EP16 commit `8949092c` and its predecessors `39bacbe4`, `cfd57a23`, `78328d3c`, `0810afea`, `d811a076`, and `05227ee4`.

## Implemented in this round

| Latest EP16 mechanism | EP32 R18 implementation | Verification state |
| --- | --- | --- |
| Register-resident weighted accumulation of two ready rows | `combine_server_dedup_reduce.h`, used by both partial and final aggregation | Code review complete, device profiling pending |
| Preserve FP32 add order while pairing rows | `AddTwo` computes `(sum + A*wa) + B*wb` | Code review complete |
| Two input lanes with prefetch and slot reuse | Partial and final aggregation preload two lanes, release both V-MTE2 events, then fetch the next pair | Code review complete, device profiling pending |
| Scalar fallback for one lane or hidden sizes not divisible by 64 | Existing Cast/Muls/Add path retained in `AggregateScalar` | Code review complete |
| Remove EP32 generic path's internal WQE builder | `TransferBatch` uses public `UbxTransport::Put` for partial and relay sends. `combine_wqe_prepare.h` is removed | Code review complete, device profiling pending |

## Already present before R18

- EP32 direct triple metadata `[source_rank, source_token, topk_slot]`
- world32 Group8 intra-host schedule and cross-host RDMA path
- per-core FM/Clos order rotation
- split partial and final receiver pools
- source weights retained by Dispatch and consumed by Combine
- per-token member and final readiness probing
- same-card relay storage keyed by token and TopK slot
- L2/ICache benchmark harness and stage profiling entry points

## Still missing from latest EP16 and requiring separate EP32 work

1. The latest EP16 BF16 codec and format-aware 12-frame wire path are not enabled in EP32. EP32 still uses the generic fixed packet stride so its flag and receive layout remain compatible with the current Dispatch contract.
2. EP16 wave-format publication and ordered RoCE ready batches are not copied into EP32. EP32 still uses the existing per-row packet flag contract.
3. EP16 short-row striping and contiguous public UDMA coalescing are not yet enabled in the EP32 direct sender. The current sender still uses the generic destination-index scan and `TransferBatch` staging capacity.
4. EP16 global length bounds cannot be copied verbatim because EP32 does not receive the EP16 `num_tokens_per_rank` table. A device-side length table must be added to the existing EP32 handle contract before this optimization is enabled.
5. EP16 intra-host RDMA diversion remains excluded. EP32 keeps intra-host FM/Clos local and reserves RDMA for cross-host traffic.

## Required validation

R18 must first compile and pass BS1 correctness. It then needs H4096, E640, K8, BF16 Combine with Shared Smooth INT8 Dispatch at BS1/32/128/256/448/512. Use one initialization, StaticKernel, ACL Graph, L2 refresh plus valid activation prefetch, 64 KiB ICache NOP, stream clock alignment, warmup 5, 10 iterations and the tail 5 mean. Return clean and stage profiling, precision, rank spread, FM/Clos/RDMA bytes and effective bandwidth, partial/final reduction timestamps, and SQ reuse checks.
