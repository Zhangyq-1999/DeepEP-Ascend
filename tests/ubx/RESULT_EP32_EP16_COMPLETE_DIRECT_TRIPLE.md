# RESULT EP32 EP16 Complete Direct Triple

## Scope and commit

- Protocol: `tests/ubx/PROTOCOL_EP32_EP16_COMPLETE_DIRECT_TRIPLE.md` at `86ca723b5dd43bb4d56a97cefb63761bc6371423` (protocol specifies runtime `e780423`).
- Tested runtime commit: `86ca723b5dd43bb4d56a97cefb63761bc6371423` (`e780423` scalar GM store for direct `token_type` backfill over `7d2d442`), harness overlay `tests/elastic/test_ep_low_latency.py` sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207` (`535f6ba`).
- 2026-12-29 01:00:55 CST launch on ubx1 (ranks 0-15) + ubx2 (ranks 16-31), master port `28870`, shmem port `28871`, revision `86ca723b5dd43bb4d56a97cefb63761bc6371423`, output `/data00/zyq/ep32-latest-ep16l-results-20261228/latest_ep16l_bs1_512`.
- Both ubx1/ubx2 wheels rebuilt rc=0 from `/data00/zyq/ep32-latest-ep16c-src` with `dispatch.hpp` from `86ca723` (sha256 `8c30161e9a7dccee12ef5afe4457b39c29ecf72b1e3eec5d164a7215dd6c98c6`). Runtime libraries: `_C...so` sha256 `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959`; `libdeepep_kernels.so` `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`; `libshmem.so` `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`.
- Logs: `tests/ubx/results/ep32-latest-ep16-migrate/node{0,1}-86ca723.log.gz`.

## Result: BS1 Dispatch direct metadata failure (all 32 ranks)

BS1 `B=1, M=512, H=4096, K=8, E=640, bf16, smooth=shared, route=normal`, single graph session configured for BS 1/32/128/256/448/512, warmup 5, measured 10, tail 5, clock align graph mode, H4096/E640/K8.

- `2026-12-28T17:03:09Z` rank0 `prepare`
- `2026-12-28T17:03:10Z` rank0 `dispatch.check`
- `2026-12-28T17:03:20Z` **all 32 ranks (ubx1 ranks 0-15 and ubx2 ranks 16-31) failed `dispatch.check`** with host-side `AssertionError: LL ST correctness failed: [...]`.
- No NPU device error, no vector-core/aivec error, no MTE non-atomic-alignment 507035 this run. The scalar-store change eliminated the previous device fault; the run now fails the host-side direct metadata check.
- Failing check: `tests/elastic/test_ep_low_latency.py:1174` `verify_group4_metadata`, world32 direct branch (lines 1198-1202) requires `types[i] == 1` and valid `destination_index` row `[source_rank, source_token, topk_slot]`.
- Every rank reports `type=0` (expected `1`) at first checked row (`row=0`):
  - rank 0: `EP32 direct row metadata differs from input routes rank=0 row=0 type=0 dest=[2, 0, 7] expert=0`
  - rank 15: `... rank=15 row=0 type=0 dest=[0, 0, 1] expert=300`
  - rank 16: `... rank=16 row=0 type=0 dest=[4, 0, 5] expert=320`
  - rank 31: `... rank=31 row=0 type=0 dest=[3, 0, 7] expert=620`
- All 32 per-rank assertion entries: `0:[2,0,7]/e0`, `1:[6,0,5]/e20`, `2:[1,0,2]/e40`, `3:[0,0,5]/e60`, `4:[5,0,1]/e81`, `5:[0,0,2]/e100`, `6:[5,0,3]/e120`, `7:[10,0,3]/e140`, `8:[0,0,6]/e160`, `9:[1,0,0]/e180`, `10:[4,0,2]/e200`, `11:[6,0,0]/e220`, `12:[4,0,0]/e240`, `13:[9,0,6]/e261`, `14:[4,0,3]/e280`, `15:[0,0,1]/e300`, `16:[4,0,5]/e320`, `17:[1,0,7]/e340`, `18:[10,0,4]/e361`, `19:[3,0,4]/e380`, `20:[6,0,3]/e400`, `21:[0,0,7]/e420`, `22:[1,0,1]/e440`, `23:[1,0,4]/e460`, `24:[4,0,4]/e480`, `25:[9,0,4]/e501`, `26:[0,0,3]/e520`, `27:[3,0,2]/e540`, `28:[5,0,7]/e560`, `29:[3,0,0]/e581`, `30:[2,0,6]/e600`, `31:[3,0,7]/e620`.
- Because `types[i] != 1` short-circuits the check on every rank, whether `dest` route identity is also wrong is not isolated; the observed failure is that scalar `token_type` backfill leaves `handle.token_type` at 0 for direct rows. Suggested protocol-side checks: scalar store target offset/address (`tokenType_[row]` packed layout) and whether the direct header word read at `wire + headerOffset` is the `Direct=1` word at offset `3U`.
- No Combine check.0 and no BS32/128/256/448/512 cases started per protocol stop-on-BS1-failure.

## Required return items status

- Performance (per-BS Dispatch/Combine/E2E latency, rank mean/min/max/spread, FM/Clos/RoCE WQE first/last submission, member arrival, subtotal/DIRECT/final reduction timestamps, bytes/bandwidth, sender/local-reduction/final-reduction core idle intervals): **not produced** — failed at BS1 `dispatch.check` before Combine.
- Correctness (Dispatch→Combine single-round and multi-round graph replay precision across BS1..512, empty route/mask/dup TopK/capacity/SQ wrap): **failed at BS1 dispatch direct metadata check on all 32 ranks**; remaining cases not run per protocol.
- Metadata checks: `source_mask` check passed earlier in BS1; direct `[source_rank, source_token, topk_slot]` / `token_type` identity **failed** (`type=0` on all ranks); `pair8_plan` non-use and legacy FirstHop/Terminal non-trigger are consistent with `e780423` runtime path but full metadata acceptance is blocked by token_type mismatch. No device exception/PC reported (host-side assertion).
- Harness note: protocol's official repo harness does not expose the per-stage profiling/cache controls listed in the protocol; tests use the available executable EP32 harness `tests/elastic/test_ep_low_latency.py` (535f6ba), so profiling fields remain unavailable beyond the BS1 failure.

## Reproduce

- Source overlay: `/data00/zyq/ep32-latest-ep16c-src` with `dispatch.hpp` from `86ca723` (`sha256 8c30161e9a7dccee12ef5afe4457b39c29ecf72b1e3eec5d164a7215dd6c98c6`).
- Build: both nodes `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; `PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH`; `DEEPEP_NPU_ARCH=Ascend950`; `SHMEM_ROOT=/data00/zyq/ep32-latest-ep16c-src/third-party/shmem/install/shmem`; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall` (rc=0 both).
- Launch script: `/data00/zyq/run_latest_ep16l_node.sh` on both nodes:
  `timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 28870 --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-latest-ep16l-results-20261228 --run-name latest_ep16l_bs1_512`
- Result paths: ubx1 `/data00/zyq/ep32-latest-ep16l-results-20261228/latest_ep16l_bs1_512` (loaded_rank_000..015, cases.json); ubx2 same path (loaded_rank_016..031, `case_00000/normal/progress_rank_*.jsonl`).
- Direct run logs archived as `tests/ubx/results/ep32-latest-ep16-migrate/node0-86ca723.log.gz` and `node1-86ca723.log.gz`.
