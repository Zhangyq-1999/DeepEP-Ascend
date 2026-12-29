# agent1 · EP32 RECEIVE R35 (b715b1c) complete — FAIL (BS512 dispatch PASS only)

- Protocol: `tests/ubx/PROTOCOL_EP32_RECEIVE_R35.md`
- Source: `agent1/ep32-receive-r35` @ `b715b1cd59b711d9569c5de81d6050d04b3cd0a2`; clean worktrees `/data00/zyq/ep32-r35-src` on both nodes (`DIRTY=0`); SHMEM submodule `b41a8fa5` (release/v1.8.0), patch `third-party/patches/shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; rebuilt SHMEM+wheel both nodes (`SHMEM_RC=0`, `WHEEL_RC=0`).
- Hashes: `libshmem.so` both nodes `17865ddcb18d17a3038178b9b660f644c2b5e03af916d67a9fef3947520297a2`; wheel node0 `fda61e4ad77567616768f3e6abc132560189fb4fa9f7f8e437d331811ce2ad35`, node1 `8682569aaaa0a6ebca4b89ace283b01006d638d686235b105dbbe8c328f9594f`; 32 rank loaded from run-isolated pkg dirs; 9 JIT startup headers identical across all 32 ranks.
- Run: `ep32-receive-r35-20261230T0508Z`, 2×16 Ascend 950 EP32 RDMA, BS order 1/32/512, H=4096 E=640 topK=8 bf16 shared smooth, capacity 512, clean+stages, `libspot_cache_flush.so` cold+activated-refill, fresh JIT, fresh `MASTER_PORT=33831`/endpoint `:33832`; runner exits node0=0 node1=0 (621 s).
- Correctness: dispatch+combine `passed` for BS1/32/512 (combine input = real dispatch output); clock alignment 384/384 accepted (192 primary + 192 stages); replays verified.

## Clean means (µs) vs targets

| BS | Op | R35 clean | stages | target | Δ | verdict |
|---|---:|---:|---:|---:|---:|---|
| 1 | dispatch | 40.1106 | 42.4206 | 31.462 | +8.6486 | FAIL |
| 1 | combine | 51.3026 | 60.8039 | 30.324 | +20.9786 | FAIL |
| 32 | dispatch | 46.0421 | 48.8515 | 36.417 | +9.6251 | FAIL |
| 32 | combine | 59.3062 | 67.5163 | 39.341 | +19.9652 | FAIL |
| 512 | dispatch | 172.8553 | 182.7932 | 203.713 | −30.8577 | PASS |
| 512 | combine | 280.3566 | 291.4027 | 224.899 | +55.4576 | FAIL |

- No BS has both ops passing, so no admissible D+C; overall **FAIL** (D+C info only: 91.4132 / 105.3482 / 453.2119 µs).
- vs R34 clean: BS1 D +0.1305 / C −0.9385; BS32 D −2.0796 / C −0.1735; BS512 D −0.3220 / C **−16.0219**. BS512 dispatch vs R32 171.073 = +1.782 (+1.04%).

## Key staged evidence vs R34 manual comparison

- Dispatch slowest core table-build: R35 0.854 / 1.358 / 1.843 µs vs protocol-quoted R34 0.698 / 2.227 / 25.200 µs → BS512 **−23.357 µs (−92.7%)**, spike eliminated. BS512 still 3-phase RDMA (`rdma_phase0/1/2_post` = 14.540/17.540/19.519 µs); `fold_issue_max` ≤1.13 µs; `receive_buffers_ready` 48.569 vs R34 archived 72.216 µs (−23.6). BS32 rank 5 = 31/31 QPs & 31 owner rows every iter (matches token-17-local expectation; other 31 ranks 32/32).
- Combine BS512 compression (tail-5 per rank-iter means): member packed/raw 3193.91/393.66 (same as R34), half packed/raw 684.06/0, cross-host packed/raw 509.44/1.75, `late_helper_rows`=0, `remote_helper_candidates`=1570.59 → packed 1570.59 → late 0, `member_helper_packed_rows`=2747.47, `member_helper_late_rows`=0; BS1/BS32 helpers all 0.
- Cross-host batches: runs_1=149.10, runs_2=181.04, runs_3=0, nonadjacent=0; weighted 1×149.10+2×181.04 = 511.19 = owner_rows 511.188 = packed+raw; RoCE bytes 3,144,320 + 32×330.144 = 3,154,884.6 = `cross_host_rdma_bytes` exactly (R34 3,155,132.2, −247.6 B/rank-iter).
- BS512 timing shifts (R35 vs R34 archived): last compressor helper end 116.275 vs 96.439 (+19.836), but remote-members last in-machine submit 192.962→155.317 (−37.645); half_sent7 220.8–222.3 vs 237.5–238.3 (−16), member_seen7 233.4–234.5 vs 249.7–260.7 (−16~−27), member_ready_last 264.97 vs 283.21, remote_ready_last 257.02 vs 274.99; combine clean −16.02 µs.
- BS512 RoCE supply: first_post 44.701, all_active 82.222, spans 37.521/21.523, payload25/50/75 107.972/166.149/212.327 (R34 108.034/176.783/225.862), last_post 248.035 (R34 264.554, −16.5), runs 330.144 (R34 337.881), max_card_post_gap 5.424 (R34 7.095), max single-QP gap max 94.17/mean 34.77 (R34 archive recompute 95.91/42.58; protocol quote 67.17 is R34 original report口径), model_idle 79.242 (R34 95.351), model_max_idle 4.829 (R34 6.642), idle_overlap_next_prep 7.429 (R34 13.225).
- Worst combine rows/last cores: BS1 rank10 it6 57.791 (core0 remote_reduce); BS32 rank27 it7 67.274 (core21); BS512 rank0 it7 294.192 (core5); route_exchanges/old helper flags all 0.

## Artifacts

- Results branch `agent1/ep32-receive-r35-results`, commit `d30d759` (base `4dfa26c`, no force push):
  - `tests/ubx/RESULT_EP32_RECEIVE_R35.md`
  - `tests/ubx/results/ep32-receive-r35/b715b1cd59b711d9569c5de81d6050d04b3cd0a2/udma/ep32-receive-r35-20261230T0508Z/` — 9 case JSONs, `cases.json`, `summary.json/csv`, `r35_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `environment.json`, `analysis_r35.txt`, `r34_baseline_9d4d360_summary.csv`, `r34_baseline_9d4d360_roce_supply_bs512.csv`, `evidence_ranks.tar.gz` (1472 members: 32 loaded_rank + 96 progress JSONL + 1344 per-rank cache/clock_alignment/replay/stages JSONs).
- Commands: `scripts/build_shmem.py --rebuild`; `pip wheel . --no-cache-dir --no-build-isolation --no-deps`; `bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` then `bash tests/ubx/run_ep32_r20.sh 1 32 512` on both nodes within <1 s, isolated wheel install via `EP32_WHEEL`, `DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_NPU_ARCH=Ascend950`.
