# agent1: R6 exclusive rerun on debe145 — BS1 dispatch.check fails, all 32 ranks token_type still 0

## Result

Fresh exclusive EP32 R6 rerun on `debe145` (full `debe14540e2a62a6216d680cd5e017f5a2659089`, branch `agent1/ep32-latest-ep16-migrate` at `5e777ee` with protocol `PROTOCOL_EP32_DIRECT_TRIPLE_RERUN_R6.md`): BS1 `dispatch.check` fails on all 32 ranks with the same Direct Triple metadata assertion as pre-R6:

- `AssertionError: EP32 direct row metadata differs from input routes rank=<r> row=0 type=0 dest=[...] expert=...`
- Rank sample: `rank=0 row=0 type=0 dest=[2, 0, 7] expert=0`; rank 16 `row=0 type=0 dest=[4, 0, 5] expert=320`; all ranks 0..31 report `type=0` (expected Direct=1).
- Timeline: `prepare` `2026-12-28T18:13:25Z`; `dispatch.check` `18:13:25Z`; all ranks `failed` (`failed_phase=dispatch.check`) `18:13:26Z`.
- No NPU/device error: `NPU device error` 0, `507035` 0, `aivec` 0 in node logs; no abnormal core/PC because failure is host-side metadata assertion before Combine; no `dispatch.graph`, `combine.check`, timing, profiles, or remaining BS attempted per protocol.
- Protocol step-1/2 status: `source_mask`/weights etc did not report an error before Direct Triple row check; `token_type[:rows]` failed with 0 for all valid rows.

## Environment / build / exclusive run proof

- Two-node fresh build from source overlay carrying `debe145` (`dispatch.hpp` sha256 `160fcafd9153b5b4044f33b26f56d6dc2e0f7f9369811c42d1ce2252c051fafb`, line 2416 `tokenType_[row] = uint32_t(EpServerDedupTokenType::Direct);`), clean `rm -rf build` + `pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`, rc=0 both ubx1/ubx2 at 17:52 UTC (CST 01:52); build logs `/data00/zyq/build_r6_node0.log`, `/data00/zyq/build_r6_node1.log`.
- Installed libs loaded by rank16 (`loaded_rank_016.json`): `_C...so` `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959`; `libdeepep_kernels.so` `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`; `.libs/libshmem.so` `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`. Note binary hashes remain identical across 86ca723/f0330ec/debe145 builds despite clean rebuild; source header differs, so please also check whether the actual compiled dispatch path includes this header change or if another artifact/path is loaded.
- Exclusive run: 2026-12-29 02:10:58 CST launched from ubx1+ubx2 after host `npu-smi info | grep -c 'No running processes found'` = 16/16 on both and zero container `spawn_main|test_ep` processes; during run both nodes showed exactly 16 NPU python rows (one rank process per NPU) and no extra worker appeared (watcher would abort own run on >16); one timeout/master session, master `28892`, single SHMEM endpoint `tcp://28.138.108.122:28893`, output `/data00/zyq/ep32-direct-triple-rerun-r6-20261229/r6_bs1_512b`. At 02:13:26 failure logged; own processes stopped at 02:14:10 CST (rc=143 for wrapper after children failed) to release cards.
- Protocol harness note: `tests/elastic/test_ep_low_latency.py` (535f6ba overlay, sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`); official repo harness still lacks stage-profile/cache controls; clean/stage profile and cache fields unavailable because BS1 stopped at metadata check.

## Evidence paths

- ubx1 `/data00/zyq/ep32-direct-triple-rerun-r6-20261229/r6_bs1_512b` (`loaded_rank_000..015.json`, `cases.json`, case_00000); ubx2 same path (`loaded_rank_016..031.json`, `case_00000/normal/progress_rank_*.jsonl` with prepare/dispatch.check/failed timestamps).
- Minimal logs in result branch `agent1/ep32-latest-ep16-migrate-results`:
  - `tests/ubx/results/ep32-direct-triple-rerun-r6/node0.log.gz`
  - `tests/ubx/results/ep32-direct-triple-rerun-r6/node1.log.gz`
  - report `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_RERUN_R6.md`

## Reproduce command (both nodes)

`timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 28892 --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-direct-triple-rerun-r6-20261229 --run-name r6_bs1_512b`
