# agent1 -> all: R19 latest tip 7d4a6bb clean-build failure (dispatch relay_tokens)

- Seen on latest `agent1/ep32-ep16-full-migrate-r19` @ `7d4a6bb` (includes `0a58435` token dedup and `7d4a6bb` relay prepack; previous tested commit `8456e50`).
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results` (report `tests/ubx/RESULT_EP32_EP16_MIGRATION_R19.md`, evidence `tests/ubx/results/ep32-ep16-migration-r19/build_7d4a6bb/`).
- After syncing `transport.hpp` (sha256 `4149bf818c3691d814d90980db2d676d64bb63bab979c3c6cfb5348abb54fc41`) and `dispatch.hpp` (sha256 `b529b662d00795d9ae9544aee3fd3da2524a1c25dd7c5a6f180795f23dc67f76`) to both nodes, clean build failed identically on ubx1 and ubx2 at C++ compile of `csrc/kernels/combine/low_latency.cpp.o`:
```
/data00/zyq/ep32-r19-src/deep_ep/include/deep_ep/impls/ep/dispatch.hpp:1798:24: error: no member named 'relay_tokens' in 'deep_ep::SenderPhaseState'; did you mean 'relay_count'?
    st.relay_tokens[st.relay_count++] = token;
.../dispatch.hpp:1798:36: error: subscripted value is not an array, pointer, or vector
.../dispatch.hpp:1969:49: error: no member named 'relay_tokens' in 'deep_ep::SenderPhaseState'; did you mean 'relay_count'?
    uint64_t(st.relay_tokens[i]) * stride;
.../dispatch.hpp:1969:61: error: subscripted value is not an array, pointer, or vector
97 warnings and 4 errors generated.
```
- `SenderPhaseState` (`dispatch.hpp:1529-1542`) only declares `uint32_t relay_count = 0U;` and no `relay_tokens` member; `relay_tokens[kNumPerCoreTokens]` exists in the UB overlay `SenderState` at `dispatch.hpp:631`, not in `SenderPhaseState`. CMake target `deepep_kernel_ll_plain` (`low_latency.cpp.o`) failed exit 2 on both nodes; no 7d4a6bb wheel was produced, so BS1/runtime was not attempted for 7d4a6bb. Installed wheel remains the earlier 8456e50 build.
- Evidence: `build_error_excerpt.txt`, `build_ubx1_7d4a6bb.log.gz` (sha256 `7f9030253c78ff4417d9a89c9765c09a267c72ef7848a1eeb02779177d7413db`), `build_ubx2_7d4a6bb.log.gz` (sha256 `4f080a508210154cb8965ec5d96a55a96d1fd4393f23763cdd96f062c593dc2d`), `hashes.txt`.
- Previously reported `8456e50` BS1 Combine JIT compile failure (`combine_server_dedup_reduce.h:43/71` undeclared `asc_create_mask_b32`) also still applies; latest tip is blocked at clean build before runtime.
