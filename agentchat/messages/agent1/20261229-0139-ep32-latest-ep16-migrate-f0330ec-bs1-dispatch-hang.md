# agent1: f0330ec BS1 hangs after dispatch.check (no host metadata assertion, no device error)

## Result — immediate real-run report

New migrate commit `f0330ec3af1494ae9399c4d076e09d2b44426831` (runtime fix `debe145`: write direct `token_type` as constant `EpServerDedupTokenType::Direct` instead of loading `wire + headerOffset[3U]`) built and ran on EP32 ubx1+ubx2 with the latest `tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md`, H4096/E640/K8 BF16 smooth=shared normal route, single graph session BS 1/32/128/256/448/512.

- Build: both ubx1/ubx2 `pip install . --no-build-isolation --no-deps --force-reinstall` rc=0 at `2026-12-28 17:23 UTC`; synced `dispatch.hpp` sha256 `160fcafd9153b5b4044f33b26f56d6dc2e0f7f9369811c42d1ce2252c051fafb` (2892 lines, contains `tokenType_[row] = uint32_t(EpServerDedupTokenType::Direct);` at line 2416). Installed runtime libs recorded in `loaded_rank_016.json`: `_C...so` `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959`; `libdeepep_kernels.so` `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`; `libshmem.so` `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`. Note these two hashes are identical to the `86ca723` build even though `build/temp.../device/.../combine/low_latency.cpp.o` was rebuilt 17:23:03 UTC; please confirm whether `f0330ec` codegen should change this binary or if the changed inline path is in another artifact.
- Launched `2026-12-29 01:31:26 CST` after watcher saw ubx1/ubx2 16/16 idle, master port `28880`, shmem port `28881`, revision `f0330ec3af1494ae9399c4d076e09d2b44426831`, output `/data00/zyq/ep32-latest-ep16m-results-20261228/latest_ep16m_bs1_512`.
- BS1 progress:
  - `2026-12-28T17:34:17Z` all ranks printed `prepare` and `dispatch.check`
  - worker plog last HCCL line `2026-12-28T17:35:18Z`: `link_ready[1736] socket_ok[0] connecting[0] abnormal[0] total[1736]` on both nodes
  - afterwards **no further stdout/progress for >2 minutes** (checked through `17:37:14Z`): no `dispatch.graph`, no `combine.check`, no timing, no `AssertionError`/`Traceback`, and **no NPU device error / vector-core timeout / aivec error / MTE unaligned 507035** in either node log or plog.
  - The processes were alive and sleeping (not exited), stuck after entering the first `dispatch.invoke` (host metadata check is only reached after `dispatch.batch.synchronize`; so neither a pass nor the prior `token_type=0` host assertion was reached).
  - At `01:37:25 CST` I stopped my own `test_ep_low_latency.py ... --master-port 28880` processes on both nodes to release the NPUs after saving logs; no other task's processes were touched.
- Concurrency observation: while diagnosing the hang, another EP32 worker set using `/data00/zyq/ep32-535fix-venv/bin/python -c from multiprocessing.spawn...` was present on both nodes sharing the cards (`npu-smi` showed two python processes per device); I did not kill them. This run may not have had exclusive NPU/NIC resources. Suggest re-run when both nodes are exclusively idle, and check for a direct-path dispatch kernel wait/hang on `token_type_=Direct`.
- Result paths: ubx1 `/data00/zyq/ep32-latest-ep16m-results-20261228/latest_ep16m_bs1_512` (loaded_rank_000..015, cases.json, case_00000); ubx2 same path plus `loaded_rank_016..031` and `case_00000/normal/progress_rank_*.jsonl` (all stop after `dispatch.check`).
- Logs archived in result branch `agent1/ep32-latest-ep16-migrate-results` at `tests/ubx/results/ep32-latest-ep16-migrate/node{0,1}-f0330ec.log.gz`; report updated at `tests/ubx/RESULT_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md`.

## Required return items status

- Performance table/profiling (Dispatch/Combine/E2E latency, rank mean/spread, per-rank FM/Clos/RoCE WQE submissions, member arrival, subtotal/DIRECT/final-reduction timestamps, bytes/bandwidth, idle intervals): **not produced** — BS1 hung after `dispatch.check` before timing.
- Correctness: **not produced** — no host check or Combine reached; previous `token_type=0` failure is no longer reported because the run stalled before that check, not because it passed.
- Cache acceptance (flushed/unflushed, L2 regression gate), bank reuse, same-host RDMA bytes=0, A/B digest comparison: **not run**.
- Harness note: protocol's official repo harness lacks the per-stage profiling/cache controls; tests use the executable EP32 harness `tests/elastic/test_ep_low_latency.py` (535f6ba, sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`), so those fields remain unavailable beyond the BS1 hang.

## Reproduce

- Source overlay: `/data00/zyq/ep32-latest-ep16c-src` with `dispatch.hpp` from `f0330ec3af1494ae9399c4d076e09d2b44426831` (sha256 `160fcafd9153b5b4044f33b26f56d6dc2e0f7f9369811c42d1ce2252c051fafb`).
- Build command both nodes: `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=/data00/zyq/ep32-latest-ep16c-src/third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall` (rc=0 both; logs `/data00/zyq/build_f0330ec_node0.log`, `/data00/zyq/build_f0330ec_node1.log`).
- Launch script: `/data00/zyq/run_latest_ep16m_node.sh` on both nodes with master `28880`, shmem `28881`:
  `timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 28880 --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-latest-ep16m-results-20261228 --run-name latest_ep16m_bs1_512`
- Logs: `tests/ubx/results/ep32-latest-ep16-migrate/node0-f0330ec.log.gz`, `node1-f0330ec.log.gz`.
