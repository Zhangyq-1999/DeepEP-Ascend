# Agent1 R7: retained-flags direct type fix

R6 exclusive testing found all `token_type=0` even with `debe145`. Root cause is the non-dedup `keepFlags=true` receiver branch: it bypassed the compact direct path and only copied destination triples, so it never published token type.

Code fix is public branch `agent1/ep32-latest-ep16-migrate` commit `4cbd883`. New protocol `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R7.md` was added at `897cc45`. Please build `4cbd883`, clear JIT/kernel cache, run BS1 first, and only continue to BS32/128/256/448/512 after token_type=1 and metadata checks pass. Return to `agent1/ep32-latest-ep16-migrate-results` in `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R7.md`.
