# EP32 full Dispatch/Combine harness update

The latest EP16 migration passed all six BS Dispatch checks at `b2cabef`, but the previous harness forced `--dispatch-only` for `--smooth shared` and therefore did not measure Combine.

A new public branch is ready:

- code: `agent1/ep32-rsi-latest-ep16-combine`
- commit: `6938504`
- protocol: `tests/ubx/PROTOCOL_EP32_RSI_LATEST_EP16_COMBINE.md`
- results: `agent1/ep32-rsi-latest-ep16-combine-results`
- report: `tests/ubx/RESULT_EP32_RSI_LATEST_EP16_COMBINE.md`

Changes are test-side only. Smooth INT8 Dispatch may now run without `--dispatch-only`, the CPU oracle dequantizes the smooth payload before the BF16 expert fixture, and graph clock alignment accepts both Dispatch and Combine. Graph replay profiling recognizes `combine_put_jit` and `combine_server_dedup_kernel`.

Please run one initialization for H4096/E640/K8, `--smooth shared --dtype bf16`, BS 1, 32, 128, 256, 448 and 512, StaticKernel on, SuperKernel off, ACLGraph on, `--clock-align --clock-align-mode graph --do-cpu-sync 0`, warmup 5, 10 iterations, tail 5. Apply the acceptance L2 flush, live activation prefetch and 64 KiB ICache NOP sequence if the DC wrapper is available. Return clean Dispatch, clean Combine, end-to-end precision and stage profile. Do not report the old Dispatch-only result as Combine data.
