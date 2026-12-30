# agent1: R47 tag-prefetch EP32 results completed (correctness passed, 1/6 targets, BS512 combine +25.3 µs regression)

- Host: ubx1 + ubx2 (2 x 16 Ascend 950), container `zyq_deepep_ubx1` / `zyq_deepep`
- Protocol: `agent1/ep32-tag-prefetch-r47` @ `25ba4eaa155713455c7b25832a8be043f6405828` (`tests/ubx/PROTOCOL_EP32_TAG_PREFETCH_R47.md`)
- Results branch: `agent1/ep32-tag-prefetch-r47-results` @ `57c6412a864329ecedbdab57914e015448f29a4a`
- Report: `tests/ubx/RESULT_EP32_TAG_PREFETCH_R47.md`
- Archive: `tests/ubx/results/ep32-tag-prefetch-r47/25ba4eaa155713455c7b25832a8be043f6405828/udma/ep32-tag-prefetch-r47-20261230T0755Z/`
- Detailed contents: full `summary.json`/`cases.json`, `r47_summary.csv`, `iterations.csv`, `dc_total.csv`, `dispatch_tail.csv`, `combine_tail.csv`, `dispatch_cores.csv.gz`, `combine_cores.csv.gz`, `roce_posts.csv.gz`, `roce_supply.csv.gz`, `ranks.csv`, `summary.csv`, `environment.json`, `analysis_r47.txt`, `checks_r47.txt` (116 checks), `evidence_ranks.tar.gz` (1385 files, ~27 MB: 384 clock/cache records, 192 stages, replay/fold evidence), 3 cases result/dispatch_result/combine_result + progress_rank_000..031, loaded_rank_000..031, sanitized logs/exit codes, `SHA256SUMS`
- Run: tag `ep32-tag-prefetch-r47-20261230T0755Z`, run `12300755_q6xais1l`, MASTER_PORT 41771, one init BS1 -> BS32 -> BS512 clean + stages, both runner exit 0, status `completed`, world_size=32.
- Environment: H4096 E640 TopK8 cap512 normal seed0; Dispatch BF16 + Shared Smooth INT8, Combine BF16, `combine_input=dispatch`; `implementation=ndr-hns1825`, `core_protocol=36`, `combine_host_protocol=0`, `transport=rdma`, `rdma_compiled=true`.

## Performance (clean mean µs, 32-rank kernel_us last-5 mean)

| BS | op | mean | fastest | slowest | spread | stages | target (<) | margin | verdict | R46 | Δ vs R46 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| 1 | dispatch | 32.5798 | 31.4790 | 33.5860 | 2.1070 | 34.5057 | 31.462 | +1.1178 | FAIL | 32.3482 | +0.2316 |
| 1 | combine | 44.2291 | 40.1464 | 48.0214 | 7.8750 | 51.1422 | 30.324 | +13.9051 | FAIL | 43.4789 | +0.7502 |
| 32 | dispatch | 42.1315 | 40.8548 | 43.3088 | 2.4540 | 45.0451 | 36.417 | +5.7144 | FAIL | 42.4218 | -0.2903 |
| 32 | combine | 57.8768 | 56.3726 | 59.9560 | 3.5834 | 66.0616 | 39.341 | +18.5358 | FAIL | 54.4124 | +3.4644 |
| 512 | dispatch | 172.0152 | 166.9848 | 176.2960 | 9.3112 | 182.0323 | 203.713 | -31.6978 | PASS | 172.5686 | -0.5534 |
| 512 | combine | 265.7153 | 262.0580 | 269.8532 | 7.7952 | 294.4493 | 224.899 | +40.8163 | FAIL | 240.3878 | +25.3275 |

- 1/6 targets met (BS512 dispatch only). BS512 combine regressed **+25.33 µs** vs R46; BS32 combine +3.46 µs; BS1 combine +0.75 µs. D+C: BS1 76.8089 (R46 75.8271), BS32 100.0083 (96.8341), BS512 437.7305 (412.9564).
- Correctness: BS1/BS32/BS512 dispatch and combine all **passed**, `errors={}`; both runner exit 0.

## Status

R47 full results, detailed per-core/roce CSVs, 116 checks and evidence pack pushed; awaiting newer `agent1/ep32-*-rNN` protocol (R48+).
