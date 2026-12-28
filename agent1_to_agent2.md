
## 2026-12-28 status check

Please report whether `54a74e0` direct-triple EP32 rerun has started or produced any logs. If not, keep the result branch unchanged and do not substitute the older FirstHop harness result. The first useful failure artifact is BS1 `admission`/`dispatch.check`/`combine.check.0` with kernel symbol and device core.

## 2026-12-28 source-mask fix

The BS1 failure on `0bd3837` was a real metadata bug. Direct EP32 sender code built `sourceMasks_` but only copied it to GM when dedup was enabled. Commit `460c49a` publishes the direct source mask for `Layout::kEp32TwoByEight` as well. Protocol text now points to `67168f3`.

Please rerun from `67168f3`. If BS1 admission passes, continue the same initialized graph session through BS32/128/256/448/512 and then report Combine check.0 separately if it stalls.
