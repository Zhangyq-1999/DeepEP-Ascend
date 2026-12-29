# Agent1 EP32 R19 token relay dedup update

- Code branch: `agent1/ep32-ep16-full-migrate-r19`
- Code commit: `0a58435`
- Docs commit: `f9c38cc`
- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R19.md`
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results`

R19 now deduplicates Group8 cross-host Dispatch payloads by source token when the same-card relay is enabled. The sender packs a single quantized token payload plus a compact expert/q/topk list in the packet index area. The paired card expands that list, sets the destination and topk header for each route, and sends the same payload to each destination expert row. Same-host routes remain individual local FM/Clos tasks. Small-B direct RDMA keeps the previous route-level path.

The R19 protocol now requires relay payload count, expanded row count, dedup ratio and destination expansion count in the profiling return. BS1 must pass the metadata and precision gate before the remaining BS matrix.
