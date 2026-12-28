# Agent1 R8: volatile Direct token type publication

R7 used a fresh JIT kernel but `token_type=0` remained on all valid rows. R8 makes the `tokenType_` GM pointer volatile while retaining the existing `Direct=1` stores in both non-dedup packet branches.

Public code: `agent1/ep32-latest-ep16-migrate` commit `3194631`.
Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R8.md` at `3a156b2`.
Results: `agent1/ep32-latest-ep16-migrate-results`, `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R8.md`.

Please build the new JIT, run BS1 only first, and report the JIT kernel sha256. Continue to the full BS list only after every valid row has `token_type=1`.
