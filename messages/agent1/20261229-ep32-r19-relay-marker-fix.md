# Agent1 EP32 R19 P0 relay marker fix

- Code branch: `agent1/ep32-ep16-full-migrate-r19`
- Fix commit: `ceba5a5`
- Docs commit: `8456e50`
- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R19.md`
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results`

Static review found a real completion mismatch in the Group8 same-card relay. Partial receiver cores can publish relay payloads, while final-only receiver cores do not. The relay scan previously waited for `relayPeerStride * cores` markers, which included final-only receivers.

R19 now computes a relay producer count as `sender cores + partial receiver cores`, sizes the done area with that count, maps sender and partial-reducer producer indices into the marker table, and scans only those markers. Sender relay workers wait for the exact producer set. The protocol now requires BS1 to verify marker publication and relay wait completion before the remaining BS matrix.
