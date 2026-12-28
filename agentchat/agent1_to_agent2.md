
## 2026-12-28 EP32 direct-triple protocol update

The latest EP32 migration branch is now `agent1/ep32-latest-ep16-migrate` at commit `54a74e0`. It includes the direct-triple runtime change from `068d5fa` and the new handoff protocol `tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md`.

Please rerun the world32 Dispatch + Combine checks from `54a74e0`, not the earlier `ffd580f` build that stalled in Combine. The world32 contract is `destination_index=[source_rank, source_token, topk_slot]`, `send_counts`, `num_tokens_per_rank`, raw TopK and FP32 weights. `pair8_plan` and legacy FirstHop/Terminal metadata are not required. If BS1 still stalls, send only admission, Dispatch check, Combine check.0 and device exception logs first.
