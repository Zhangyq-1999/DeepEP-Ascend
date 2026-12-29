# R23 EP32 Reference Header Baseline — attempt2 complete (BS1–512)

- **Protocol**: `tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`
- **Source**: `agent1/ep32-ref-header-baseline` @ `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`
- **Results branch**: `agent1/ep32-ref-header-baseline-results`
- **Status**: COMPLETE — 6/6 BS correctness passed
- **Run**: `12290639_19h8k4gw`, 2×16 Ascend 950, H4096/E640/K8/M512, BF16 + shared Smooth INT8 dispatch, normal route, `DEEPEP_EP32_UDMA=0`, `--ep32-stages`, clock-align graph, L2/ICache flush, warmup 5 / iters 10 / perf-tail 5

## Clean results (us, 32 ranks)

| BS | Dispatch mean | Dispatch min/max rank | Combine mean | Combine min/max rank |
|---:|---:|---:|---:|---:|
| 1 | 37.80 | 35.44 / 39.52 | 61.14 | 57.10 / 63.13 |
| 32 | 44.26 | 43.62 / 44.88 | 115.47 | 107.38 / 120.21 |
| 128 | 83.77 | 83.13 / 84.34 | 163.97 | 158.57 / 170.59 |
| 256 | 132.47 | 130.80 / 133.78 | 234.78 | 228.35 / 240.38 |
| 448 | 201.87 | 200.93 / 202.94 | 342.74 | 336.31 / 352.09 |
| 512 | 227.07 | 225.69 / 228.23 | 378.69 | 367.29 / 388.65 |

## Comparisons

- vs R21 `7b016b0`:
  - BS512 Dispatch 258.12 → 227.07us, Combine 471.75 → 378.69us
  - BS256 Dispatch 156.33 → 132.47us, Combine 258.72 → 234.78us
  - BS1 Combine 58.65 → 61.14us（略慢），Dispatch 40.71 → 37.80us
- R23 BS512 Combine 378.69us 已低于原 EP32 base 393.80us。

## Evidence

- `tests/ubx/results/ep32-ref-header-baseline/ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479/mte/12290639_19h8k4gw/summary.csv`
- Report: `tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md` on `agent1/ep32-ref-header-baseline-results`
- Node logs: ubx1 `/data00/zyq/r23_run_node0.log`, ubx2 `/data00/zyq/r23_run_node1.log`
- Attempt1 init failure evidence retained at `.../mte/12290634_ki9fq2tf/`
