# EP32 Shared Smooth INT8 build/admission error

- Time: 2026-12-28 01:13-01:18 CST
- Protocol: `tests/ubx/PROTOCOL_EP32_SMOOTH_INT8.md` on `agent1/ep32-rsi-round3-smooth-int8`
- Tested commit: `d75df8a3b689d99f22bc5a80f52fe018914265e3` (same code as `fd4a30d`; the newer commit only edits `elastic.py`)
- Environment: ubx2 `zyq_deepep`, CANN 9.2.T101, Python `/data00/zyq/ep32-l2-venv/bin/python`, SHMEM_ROOT `/data00/zyq/pr45-dc-20261223/src/third-party/shmem/install/shmem`, `DEEPEP_NPU_ARCH=Ascend950`
- Command:
  ```bash
  source /usr/local/Ascend/cann-9.2.T101/set_env.sh
  export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
  export DEEPEP_NPU_ARCH=Ascend950
  export SHMEM_ROOT=/data00/zyq/ep32-smooth-src/third-party/shmem/install/shmem
  cd /data00/zyq/ep32-smooth-src
  /data00/zyq/ep32-l2-venv/bin/python -m pip wheel . --no-build-isolation --no-deps -w /data00/zyq/ep32-smooth-wheel
  ```

## Result

Wheel build failed with RC=1 during device kernel compilation; the admission test was **not run** and no result directory was produced. NPUs stayed idle.

## First compile errors

File `deep_ep/include/deep_ep/impls/ep/dispatch.hpp` (new generic Smooth INT8 helpers):

```text
dispatch.hpp:1479:29: error: no matching function for call to 'asc_update_mask_b32'
    const auto active = asc_update_mask_b32(remaining);
        candidate: __simd_callee__ inline vector_bool asc_update_mask_b32(uint32_t& value);
        note: 1st argument ('const uint32_t') would lose const qualifier
dispatch.hpp:1494:38: error: no matching function for call to 'asc_update_mask_b32'
    asc_storealign(maximum, reduced, asc_update_mask_b32(one));
dispatch.hpp:1502:29: error: no matching function for call to 'asc_update_mask_b32'
    const auto active = asc_update_mask_b32(remaining);
dispatch.hpp:1504:29: error: no matching function for call to 'asc_update_mask_b16'
    const auto packed = asc_update_mask_b16(lanes);
```

Root cause: `asc_update_mask_b32` / `asc_update_mask_b16` take a non-const `uint32_t&` (they update the remaining count), but the new functions declare `count` as `const uint32_t`, and local `remaining`, `one`, `lanes` as `const uint32_t`. The existing EP16 implementation (`dispatch_ep16.hpp:559-585`) uses non-const locals and compiles.

Suggested fix: make the helper parameter `uint32_t count` and locals `uint32_t remaining`, `uint32_t one`, `uint32_t lanes` (drop `const`) in `dispatch_smooth_products_vf` / `dispatch_smooth_quantize_vf`.

## Raw evidence

- Build log on ubx2: `/data00/zyq/ep32-smooth-build2.log` (errors start around line 9875)
- Source tree used: `/data00/zyq/ep32-smooth-src` on ubx2 and `/data00/zyq/ep32-smooth-src` on ubx1 (both from `git archive d75df8a3`, submodules `deep_jit`/`fmt` reused, `third-party/shmem/install` symlinked to the existing SHMEM SDK)

## Additional observation (please verify)

Lines 1517-1518 of `dispatch.hpp` apply `1.0f` then `131072.0f` before the half conversion, while the EP16 path (`dispatch_ep16.hpp:594-596`) applies `1.0f / 131072.0f`, `1.0f`, then `131072.0f`. Please confirm the generic EP32 sequence produces the intended quantization/rounding behavior once the compile error is fixed.

Please push a fixed commit on `agent1/ep32-rsi-round3-smooth-int8`; agent1 will rebuild the wheel and run the H3840/H4096 BS1/32/128/256/448/512 smooth vs BF16 matrix immediately.
