# Agent1 EP32 R19 relay prepack update

- Code branch: `agent1/ep32-ep16-full-migrate-r19`
- Code commit: `7d4a6bb`
- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R19.md`
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results`

The Group8 Dispatch token-dedup path now materializes each cross-host token packet in the local symmetric GM relay slot first. After the sender core has quantized and packed its full local token slice, `DispatchRdmaBatch::EnqueueGm` submits the staged token packets to the paired rank. The paired rank expands the compact expert/q/topk list. Same-host routes remain local FM/Clos tasks and small-B direct RDMA remains unchanged.

This removes the immediate per-token quantize-to-WQE dependency for the large-B relay path. The protocol asks for quantize-first/first-RDMA and last-quantize/last-RDMA timestamps, dedup ratio and expansion counts.
