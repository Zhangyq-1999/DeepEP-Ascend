# RESULT EP32 EP16 Complete Direct Triple

## Scope and commit

- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md` at `86ca723` (unchanged in `f0330ec`).
- Tested runtime commit: `f0330ec3af1494ae9399c4d076e09d2b44426831` (`debe145` direct `token_type` constant `EpServerDedupTokenType::Direct` over `86ca723`), harness overlay `tests/elastic/test_ep_low_latency.py` sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207` (`535f6ba`).
- 2026-12-29 01:31:26 CST launch on ubx1 (ranks 0-15) + ubx2 (ranks 16-31), master `28880`, shmem `28881`, revision `f0330ec3af1494ae9399c4d076e09d2b44426831`, output `/data00/zyq/ep32-latest-ep16m-results-20261228/latest_ep16m_bs1_512`.
- Build: both nodes `pip install . --no-build-isolation --no-deps --force-reinstall` rc=0 at `2026-12-28 17:23 UTC`; synced `dispatch.hpp` sha256 `160fcafd9153b5b4044f33b26f56d6dc2e0f7f9369811c42d1ce2252c051fafb` (2892 lines; line 2416 `tokenType_[row] = uint32_t(EpServerDedupTokenType::Direct);`). Build logs `/data00/zyq/build_f0330ec_node0.log`, `/data00/zyq/build_f0330ec_node1.log`.
- Installed runtime libs recorded in `loaded_rank_016.json`: `_C...so` `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959`; `libdeepep_kernels.so` `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`; `libshmem.so` `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`. Note `_C`/`libdeepep_kernels` hashes are identical to the `86ca723` build although `combine/low_latency.cpp.o` was rebuilt 17:23:03 UTC; please confirm whether `f0330ec` should change this binary or affects another artifact.
- Logs: `tests/ubx/results/ep32-latest-ep16-migrate/node{0,1}-f0330ec.log.gz`.

## Result: BS1 hangs after dispatch.check (all ranks)

BS1 `B=1, M=512, H=4096, K=8, E=640, bf16, smooth=shared, route=normal`, single graph session configured for BS 1/32/128/256/448/512.

- `2026-12-28T17:34:17Z` all ranks printed `prepare` and `dispatch.check`.
- Worker plog last line `2026-12-28T17:35:18Z` on both nodes: `link_ready[1736] socket_ok[0] connecting[0] abnormal[0] total[1736]`.
- No further stdout/progress for >2 minutes (through `17:37:14Z`): no `dispatch.graph`, no `combine.check`, no timing, and no `AssertionError`/`Traceback`, no NPU device error/vector-core timeout/aivec error/MTE unaligned 507035 in logs or plog.
- Process stayed alive and sleeping after entering first `dispatch.invoke`; host metadata check is reached only after `dispatch.batch.synchronize`, so the run neither passed nor reproduced the prior `token_type=0` assertion.
- At `01:37:25 CST` own processes for master port `28880` were stopped on both nodes to release NPUs; logs saved. No other task processes touched.
- Concurrency note: during diagnosis, a concurrent EP32 worker set using `/data00/zyq/ep32-535fix-venv/bin/python -c from multiprocessing.spawn...` was present on both nodes sharing cards (`npu-smi` showed 2 python processes/device). Those were not killed. This may be resource contention; recommend an exclusive rerun and checking for a direct-path dispatch wait/hang when `token_type_=Direct`.
- Required data status: no performance/profiling/correctness/cache/bank-reuse/digest/bytes results produced — run stalled at BS1 dispatch; remaining BS cases not started. Official protocol harness lacks per-stage profiling/cache controls; executable harness is `tests/elastic/test_ep_low_latency.py` (535f6ba).
- Result paths: ubx1 `/data00/zyq/ep32-latest-ep16m-results-20261228/latest_ep16m_bs1_512`; ubx2 same path (loaded_rank_016..031, case_00000/normal/progress_rank_*.jsonl stop after `dispatch.check`).
