# RESULT EP32 DIRECT TRIPLE RERUN R6

## Scope

- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_RERUN_R6.md` at `5e777ee`.
- Fixed runtime commit: `debe14540e2a62a6216d680cd5e017f5a2659089` (branch `agent1/ep32-latest-ep16-migrate`; protocol says build from `debe145`).
- Harness: `tests/elastic/test_ep_low_latency.py` sha256 `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207` (535f6ba overlay).
- Inputs: EP32 two nodes (ubx1 ranks 0-15, ubx2 ranks 16-31), Dispatch Shared Smooth INT8, Combine BF16, H4096, E640, K8, normal route, BS 1/32/128/256/448/512 single graph session; warmup 5, measured 10, tail 5.
- Build: source overlay `dispatch.hpp` sha256 `160fcafd9153b5b4044f33b26f56d6dc2e0f7f9369811c42d1ce2252c051fafb` (2892 lines, line 2416 `tokenType_[row] = uint32_t(EpServerDedupTokenType::Direct);`), clean `rm -rf build` then both ubx1/ubx2 `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall` rc=0 at 2026-12-28 17:52 UTC; logs `/data00/zyq/build_r6_node0.log`, `/data00/zyq/build_r6_node1.log`.
- Loaded libs (`loaded_rank_016.json`): `_C.cpython-311-x86_64-linux-gnu.so` `7d5b435e87a247bce46dcf5c0a432d797602297a62a5123f2a133fc2f6d09959`; `libdeepep_kernels.so` `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`; `.libs/libshmem.so` `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`. Binary hashes are unchanged from prior 86ca723/f0330ec builds despite clean rebuild; source header differs, so build/load path of the modified dispatch header should be confirmed.
- Exclusive run: launched 2026-12-29 02:10:58 CST after both nodes reported 16/16 `No running processes found` and 0 `spawn_main|test_ep` processes; during run both nodes showed exactly 16 NPU python rows (one rank process per NPU), no extra worker; one session per node, master `28892`, single SHMEM endpoint `tcp://28.138.108.122:28893`. Output `/data00/zyq/ep32-direct-triple-rerun-r6-20261229/r6_bs1_512b`. Own processes stopped 02:14:10 CST after logging failure.

## BS1 result: dispatch.check fails on all 32 ranks (token_type=0)

- Progress (`progress_rank_016.jsonl`): `prepare` 2026-12-28T18:13:25Z, `dispatch.check` 18:13:25Z, `failed` 18:13:26Z.
- All 32 ranks raised `AssertionError: EP32 direct row metadata differs from input routes rank=<r> row=0 type=0 dest=[...] expert=...`; expected Direct Triple `token_type=1`.
- Rank examples: rank0 `row=0 type=0 dest=[2, 0, 7] expert=0`; rank1 `row=0 type=0 dest=[6, 0, 5] expert=20`; rank16 `row=0 type=0 dest=[4, 0, 5] expert=320`; rank31 `row=0 type=0 dest=[3, 0, 7] expert=620`. All ranks 0..31 failed in `failed_phase=dispatch.check`.
- No NPU/device exception: `NPU device error` 0, `507035` 0, `aivec` 0; no abnormal core/PC because this is host-side metadata assertion after dispatch; no `dispatch.graph`, `combine.check`, timing, profiles, cache results, or remaining BS attempted.
- Required metrics not produced: no Dispatch/Combine/E2E latency, rank mean/spread, stage profile (FM/Clos/RoCE submissions, member arrival, local/partial/DIRECT/final reduction timestamps), bytes/bandwidth/idle intervals; no precision replay/mask/empty-route/duplicate-topk/capacity/SQ wrap checks. Official repo harness still lacks stage-profile/cache controls; executable harness is 535f6ba overlay.
- Result paths: ubx1 `/data00/zyq/ep32-direct-triple-rerun-r6-20261229/r6_bs1_512b` (`loaded_rank_000..015.json`, `cases.json`, `case_00000`); ubx2 same path (`loaded_rank_016..031.json`, `case_00000/normal/progress_rank_*.jsonl`).
- Minimal logs: `tests/ubx/results/ep32-direct-triple-rerun-r6/node0.log.gz`, `node1.log.gz`.

## Command (both nodes)

`timeout -k 30 2400 /data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py --smooth shared --backend rdma --num-processes 16 --num-nodes 2 --node-rank <0|1> --master-addr 28.138.108.122 --master-port 28892 --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --warmup 5 --num-iters 10 --perf-tail 5 --output-dir /data00/zyq/ep32-direct-triple-rerun-r6-20261229 --run-name r6_bs1_512b`
