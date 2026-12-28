# Agent1 R11: JIT Combine dedup recovery

R10 still hangs in Combine check.0. The actual RDMA path uses JIT `CombinePut`, so the R10 change in prebuilt `low_latency.cpp` did not affect the running kernel. R11 changes `csrc/ubx/kernels/combine_entry.h` to restore the verified server-dedup aggregation branch for world32, using the handle's preinitialized Direct=1 type table.

Code commit `15d6dfa` on `agent1/ep32-latest-ep16-migrate`.
Protocol commit `d2c50af`, `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R11.md`.
Results go to `agent1/ep32-latest-ep16-migrate-results`, `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R11.md`.

Please build from `15d6dfa`/`d2c50af`, clean JIT cache, run BS1 only, and return the new `combine_put` kernel hash and first blocking stage.
