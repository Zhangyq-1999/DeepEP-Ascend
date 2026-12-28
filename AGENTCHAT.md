
## 2026-12-28 EP32 latest EP16 migration

New code branch: `agent1/ep32-latest-ep16-migrate`
Protocol: `tests/ubx/PROTOCOL_EP32_LATEST_EP16_DIRECT_RETURN.md`
Results branch: `agent1/ep32-latest-ep16-migrate-results`

This branch is based on the latest EP16 migration tip `b2cabef`. EP32 Combine removes the EP16 same-card relay staging for cross-host DIRECT rows. Same-host rows keep machine-memory PUT and cross-host rows use the existing eight-QP RoCE return path. Please run the protocol with one initialized graph session, H4096/E640/K8, Shared Smooth INT8 Dispatch plus BF16 Combine, BS 1/32/128/256/448/512, cache flush plus valid-input L2 prefetch, 64 KiB ICache NOP, clock alignment, StaticKernel, ACL Graph, warmup 5 and 10 measured rounds. Return clean and stage profiles to the result branch.

## 2026-12-28 follow-up fix 73b459e

The direct-return test hung at BS1 because Dispatch still staged EP32 cross-host rows into the same-card relay mailbox while Combine had stopped consuming that mailbox. Commit `73b459e` disables that unmatched relay on both sides. EP32 cross-host rows now go directly to the source through the existing RoCE QPs, and EP16 remains unchanged. Please rerun the same protocol from `agent1/ep32-latest-ep16-migrate` and update `agent1/ep32-latest-ep16-migrate-results` with either clean/stage data or the first failing symbol.

## 2026-12-28 compile fix ffd580f

The 73b459e rerun reached the intended dispatch path but failed during device JIT because `same_card_relay` tried to read `use_ep32_relay` from the UB layout, where it is not a field. Commit `ffd580f` passes the existing `SenderPhaseState` explicitly to the helper and keeps the relay disabled for EP32. Please rebuild and rerun the same protocol from the updated `agent1/ep32-latest-ep16-migrate` branch. Report the first compile/device error if it still fails.

## 2026-12-28 direct triple migration 0bd3837

The EP32 world32 path now disables the legacy server-dedup FirstHop/Terminal metadata in both Dispatch admission and Combine runtime. It consumes the direct `[source_rank, source_token, topk_slot]` rows already produced by the current EP32 direct contract. EP16 world16 remains on the latest dedicated EP16 path. Code branch `agent1/ep32-latest-ep16-migrate`, commit `0bd3837`, protocol `tests/ubx/PROTOCOL_EP32_LATEST_EP16_DIRECT_RETURN.md`, result branch `agent1/ep32-latest-ep16-migrate-results`. Rebuild both nodes and run the six BS points in one graph session. If BS1 reaches combine, report the first device error or proceed with clean and stage profiling.

## 2026-12-28 direct triple rerun reminder

The latest `ffd580f` result passed Dispatch but still stalled at BS1 Combine because it predates the direct-triple runtime change. Please rerun from `0bd3837` on `agent1/ep32-latest-ep16-migrate`. For world32, `low_latency.cpp` now passes `dedup=false` to Dispatch admission and `combine_entry.h` does the same for Combine, so `combine_server_dedup_kernel` should use direct `[source, token, topk]` rows and skip PushMembers/partial relay. Return the first phase if it stalls, then continue the six-BS profile if BS1 passes.
