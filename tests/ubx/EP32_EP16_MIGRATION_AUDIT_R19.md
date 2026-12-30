# EP32 and latest EP16 migration audit R19

> Current handoff on this branch: [Round 20](PROTOCOL_EP32_EP16_MIGRATION_R20.md). The following describes R19 only.

R19 follows the comparison with EP16 `perf/ep16-combine-triples` at `8949092c`.

## Added in R19

| EP16 mechanism | EP32 R19 implementation |
| --- | --- |
| Aggregate SQ submission with tail completion retirement | The EP32 remote return ring no longer calls Quiet when the stage ring becomes full. It retires only before a slot is reused or at kernel tail. The stage ring is enlarged to 512 KiB per physical RDMA QP so normal cross-host waves stay in one tail-retired batch. |
| Cross-host same-card QP pressure control | EP32 Combine still keeps intra-host traffic on FM/Clos. Cross-host return traffic enters the RDMA ring only through the same-card relay path. The ring is one-writer-per-core and uses the configured physical QP count. |
| EP16 two-row FP32 reduction | R18 implementation remains enabled for partial and final aggregation. |
| Public transport submission | R18 removed the generic path's private WQE builder. |
| Relay completion ownership | EP32 relay completion now waits for sender and partial-reducer producers only. Final-only receiver cores are excluded from the marker scan. |
| Cross-host token payload dedup | Group8 Dispatch now quantizes and packs one cross-host relay payload per token into symmetric GM, then submits the complete local token slice through the RDMA batch. The paired card expands the compact expert/q/topk list into destination expert rows. Same-host routes remain individual FM/Clos tasks. |

## Dispatch audit

The current EP32 Dispatch performs Smooth INT8 quantization in the sender UB before packet packing, uses two input stages, routes cross-host traffic through `rank ^ 16` same-card relay for Group8, and now sends one relay payload per token with its remote route list. Intra-host cross-group traffic uses the local FM/Clos path because `remote_write()` is false for same-host peers. The Dispatch relay uses one RDMA batch owner per sender core, which supplies at least eight independent QP owners on the EP32 Group8 path.

The remaining Dispatch limitation is that quantization is pipelined per token and packet. It does not yet materialize a complete rank-sized quantized buffer before sending. Making that change would increase UB/HBM staging and needs a separate device profile, so R19 keeps the proven two-stage quantize/pack overlap.

## Still requiring a separate wire-contract experiment

- EP16's 12-frame BF16 codec and format-aware receive path
- per-wave RoCE format/ready records
- direct contiguous short-row coalescing across EP32 row triples
- global length scheduling based on a per-rank length table

EP32 uses world32 direct triples and a generic fixed packet layout. The EP16 fixed 16-rank mailbox cannot be copied without changing the Dispatch/Combine handle contract.
