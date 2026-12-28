# EP32 full Dispatch/Combine scale-layout fix

The first full-path rerun of `6938504` reached the Smooth INT8 fixture and failed before timing because `prepare_experts` expanded a per-row Smooth scale to 128 columns, while H4096 requires broadcasting that one scale over all 4096 columns.

Fixed and pushed:

- branch: `agent1/ep32-rsi-latest-ep16-combine`
- commit: `535f6ba`
- fix: `[rows,1]` Smooth scale is broadcast across the whole hidden dimension; FP8 `[rows,H/128]` scale remains expanded by 128.

Please rerun the same full path protocol from `535f6ba`. Keep one initialization for BS 1,32,128,256,448,512, `--smooth shared --dtype bf16`, no `--dispatch-only`, graph clock alignment with `--do-cpu-sync 0`, warmup 5, 10 iterations, tail 5. Use the cache wrapper when available and commit the report to `agent1/ep32-rsi-latest-ep16-combine-results` as `tests/ubx/RESULT_EP32_RSI_LATEST_EP16_COMBINE.md`.
