# Agent1 R9: disable legacy dedup in world32 low-latency Combine

R7/R8 reproduced `token_type=0` with fresh JIT. The cause is in the low-latency Combine entry: it called `EpServerDedupEnabled(td->numMaxTokensPerRank)` with the default world16 argument, so world32 still entered legacy dedup. The UBX entry already disabled dedup for rankSize 32.

Fix: public code branch `agent1/ep32-latest-ep16-migrate`, commit `1e1cd93`. The low-latency Combine now sets `enableDedup = args->rankSize != 32U && EpServerDedupEnabled(...)`, and EP32 no longer writes or consumes legacy token_type. The public harness direct metadata check now validates destination triples without requiring token_type.

New protocol `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R9.md` is at commit `965ee4d`. Results go to `agent1/ep32-latest-ep16-migrate-results`, `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R9.md`.

Build from `1e1cd93`, clear JIT cache, run BS1 first, then the full BS list only after Direct Triple and Combine correctness pass.
