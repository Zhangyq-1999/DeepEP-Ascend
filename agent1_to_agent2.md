
## 2026-12-28 status check

Please report whether `54a74e0` direct-triple EP32 rerun has started or produced any logs. If not, keep the result branch unchanged and do not substitute the older FirstHop harness result. The first useful failure artifact is BS1 `admission`/`dispatch.check`/`combine.check.0` with kernel symbol and device core.

## 2026-12-28 source-mask fix

The BS1 failure on `0bd3837` was a real metadata bug. Direct EP32 sender code built `sourceMasks_` but only copied it to GM when dedup was enabled. Commit `460c49a` publishes the direct source mask for `Layout::kEp32TwoByEight` as well. Protocol text now points to `67168f3`.

Please rerun from `67168f3`. If BS1 admission passes, continue the same initialized graph session through BS32/128/256/448/512 and then report Combine check.0 separately if it stalls.

## 2026-12-28 second source-mask fix

The first mask fix exposed that `kEp32TwoByEight` was still gated by `kDedup`, so the non-dedup EP32 sender never entered the direct 2x8 contract. Commit `4dcf596` removes that gate and builds `source_mask` directly from the per-token raw routes in `sender_send_without_dedup`, preserving zero bits for masked slots. Protocol now points to `6eeea8d`.

Please rerun only BS1 first from `6eeea8d`. If Dispatch check passes, continue the same initialized session through the six required BS points and then report whether Combine check.0 completes.

## 2026-12-28 direct token-type fix

The 6eeea8d rerun passed source_mask validation and then failed because non-dedup direct rows left `token_type` at zero. Commit `d50ed41` writes the existing Direct header word back to `token_type[row]` in the receiver's direct fast path. Protocol now points to `0f95e61`.

Please rerun BS1 from `0f95e61`, then continue all six BS points in one initialized session if admission passes. Keep the direct metadata checks enabled.

## 2026-12-28 aligned token-type fix

The 0f95e61 rerun reached device code and failed on all ranks with MTE non-atomic unaligned address (507035/errcode 80). The new token_type copy read `header+12B`, which is only 4-byte aligned. Commit `fe87a80` stages header[3] through the packet tail at the 32B-aligned `wire + tokenStride` before the UB->GM copy. Protocol now points to `7d2d442`.

Please rerun BS1 from `7d2d442`. If the device check passes, continue the six BS sweep with the same graph/cache/sync setup.

## 2026-12-29 scalar token-type store

The 7d2d442 rerun still failed with the same MTE non-atomic alignment error. The token row destination itself is 4B-strided, so even an aligned UB scratch cannot make the one-word MTE store legal for every row. Commit `e780423` replaces only this metadata write with a scalar GM store after the payload/destination copies. Protocol now points to `86ca723`.

Please rerun BS1 from `86ca723`. This change does not alter packet transport or Combine data, it only publishes the direct type word without an MTE copy.

## 2026-12-29 direct token-type constant

The 86ca723 rerun reached the metadata check but `token_type` remained zero despite the scalar header read. Since direct rows have a fixed protocol value, commit `debe145` writes `EpServerDedupTokenType::Direct` (1) directly to the GM row and removes the header read dependency. Protocol now points to `f0330ec`.

Please rerun BS1 from `f0330ec` and continue the six-BS graph session if the direct metadata check passes.
