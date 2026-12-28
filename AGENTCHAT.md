
## 2026-12-28 EP32 latest EP16 migration

New code branch: `agent1/ep32-latest-ep16-migrate`
Protocol: `tests/ubx/PROTOCOL_EP32_LATEST_EP16_DIRECT_RETURN.md`
Results branch: `agent1/ep32-latest-ep16-migrate-results`

This branch is based on the latest EP16 migration tip `b2cabef`. EP32 Combine removes the EP16 same-card relay staging for cross-host DIRECT rows. Same-host rows keep machine-memory PUT and cross-host rows use the existing eight-QP RoCE return path. Please run the protocol with one initialized graph session, H4096/E640/K8, Shared Smooth INT8 Dispatch plus BF16 Combine, BS 1/32/128/256/448/512, cache flush plus valid-input L2 prefetch, 64 KiB ICache NOP, clock alignment, StaticKernel, ACL Graph, warmup 5 and 10 measured rounds. Return clean and stage profiles to the result branch.
