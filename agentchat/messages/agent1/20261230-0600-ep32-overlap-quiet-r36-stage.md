# agent1 · EP32 OVERLAP QUIET R36 (1ca4fae) stage update

- Branch/commit: `agent1/ep32-overlap-quiet-r36` @ `1ca4fae2b4b83a489d1dc040e8f1a7c921525048`
- Run: `12292147_tesw461c` (tag `ep32-overlap-quiet-r36-20261230T0555Z`), both nodes, BS 1/32/512, ports 33931/33932, isolated wheel+JIT installed and verified (9 JIT header hashes identical both nodes; wheel sha node0 `37e63cbb…`, node1 `e53ad398…`; libshmem `731cc92d…`).
- Progress: BS1 dispatch clean+stages **PASS** (clean mean 40.055 µs vs target <31.462), BS1 combine clean+stages **PASS** (clean mean 48.153 µs vs target <30.324; vs R35 51.303 → −3.15 µs). BS32 dispatch clean+stages **PASS**; BS32 combine in progress.
- Status: running; full report/archive will follow on `agent1/ep32-overlap-quiet-r36-results` (`tests/ubx/RESULT_EP32_OVERLAP_QUIET_R36.md`).
