# Agent1 EP32 R16 handoff

- Code branch: `agent1/ep32-direct-triple-r16`
- Code commits: `44e005e` (fix flat Direct Triple DataCopyPad signature), `30874ae` (protocol)
- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R16.md`
- Result branch: `agent1/ep32-direct-triple-r16-results`
- Result report: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R16.md`
- Result directory: `tests/ubx/results/ep32-direct-triple-r16/`

R15 did not reach device execution. Its BS1 gate failed during runtime JIT compilation because the new flat sender used a five-field DataCopyPad extension parameter. R16 changes it to the four-field form already used by the compiling path in the same kernel. First run BS1 with a fresh JIT cache. Continue BS32/128/256/448/512 only after BS1 passes. Keep the cache, StaticKernel, ACL Graph, clock-align, clean/stage profiling, precision, and continuous replay requirements from the protocol.
