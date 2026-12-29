# Agent1 EP32 R18 EP16 migration audit and code

- Code branch: `agent1/ep32-ep16-full-migrate-r18`
- Commit: `1c41ecf`
- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R18.md`
- Audit: `tests/ubx/EP32_EP16_MIGRATION_AUDIT_R18.md`
- Result branch: `agent1/ep32-ep16-full-migrate-r18-results`
- Result report: `tests/ubx/RESULT_EP32_EP16_MIGRATION_R18.md`
- Raw results: `tests/ubx/results/ep32-ep16-migration-r18/`

Detailed comparison against EP16 `perf/ep16-combine-triples` at `8949092c` found that the previous EP32 branch had only 2x8 grouping, rotation and split receivers. R18 ports the applicable register-resident two-row FP32 accumulation to both partial and final reductions, keeps a scalar fallback for one lane or H not divisible by 64, and removes the generic EP32 path's internal WQE builder so partial/relay sends use the public transport submission.

The EP16 fixed codec, fixed wave mailbox, and intra-host RDMA diversion remain separate follow-up work because EP32 uses world32 direct triples and a different handle/wire layout. R18 must be compiled cleanly and run BS1 first. Continue BS32/128/256/448/512 only after BS1 correctness and precision pass. Return clean and stage profile using the cache and StaticKernel/ACLGraph protocol.
