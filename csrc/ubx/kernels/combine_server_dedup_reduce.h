// Copyright (c) 2026, Lu Lu
#pragma once

#include <c_api/reg_compute/compute/reg_mask.h>
#include <c_api/reg_compute/compute/reg_broadcast.h>
#include <c_api/reg_compute/load/loadalign.h>
#include <c_api/reg_compute/store/storealign.h>
#include <c_api/reg_compute/reg_convert.h>
#include <c_api/reg_compute/compute/reg_arith.h>

namespace UbxCombine::ServerDedupReduction {

template <bool Fp16>
struct ElementType;
template <>
struct ElementType<true> {
    using Element = half;
    using Vector = vector_half;
};
template <>
struct ElementType<false> {
    using Element = bfloat16_t;
    using Vector = vector_bfloat16_t;
};

template <bool Fp16>
__simd_callee__ inline void ToFloat(vector_float& out,
                                    typename ElementType<Fp16>::Vector in,
                                    vector_bool mask)
{
    if constexpr (Fp16)
        asc_half2float(out, in, mask, ASC_POSITION_EVEN);
    else
        asc_bfloat162float(out, in, mask, ASC_POSITION_EVEN);
}

// Keep two weighted rows in registers while updating one FP32 accumulator.
// The FP32 addition order is row A followed by row B, matching two sequential
// weighted additions in the previous implementation.
template <bool Fp16, bool First>
__simd_vf__ inline void AddTwo(__ubuf__ float* accum, __ubuf__ uint8_t* rowA, __ubuf__ uint8_t* rowB,
                               float weightA, float weightB, uint32_t elements)
{
    using Element = typename ElementType<Fp16>::Element;
    using VectorElement = typename ElementType<Fp16>::Vector;
    const auto all = asc_create_mask_b32(PAT_ALL);
    vector_float weightAReg, weightBReg;
    asc_duplicate_scalar(weightAReg, weightA, all);
    asc_duplicate_scalar(weightBReg, weightB, all);
    for (uint32_t offset = 0U; offset < elements; offset += 64U) {
        VectorElement a, b;
        vector_float x, y, productA, productB, sum, first, total;
        asc_loadalign_unpack(a, reinterpret_cast<__ubuf__ Element*>(rowA) + offset);
        asc_loadalign_unpack(b, reinterpret_cast<__ubuf__ Element*>(rowB) + offset);
        ToFloat<Fp16>(x, a, all);
        ToFloat<Fp16>(y, b, all);
        asc_mul(productA, x, weightAReg, all);
        asc_mul(productB, y, weightBReg, all);
        if constexpr (First)
            asc_duplicate_scalar(sum, 0.0f, all);
        else
            asc_loadalign(sum, accum + offset);
        asc_add(first, sum, productA, all);
        asc_add(total, first, productB, all);
        asc_storealign(accum + offset, total, all);
    }
}

template <bool Fp16, bool First>
__simd_vf__ inline void AddOne(__ubuf__ float* accum, __ubuf__ uint8_t* row, float weight, uint32_t elements)
{
    using Element = typename ElementType<Fp16>::Element;
    using VectorElement = typename ElementType<Fp16>::Vector;
    const auto all = asc_create_mask_b32(PAT_ALL);
    vector_float weightReg;
    asc_duplicate_scalar(weightReg, weight, all);
    for (uint32_t offset = 0U; offset < elements; offset += 64U) {
        VectorElement data;
        vector_float x, product, sum, total;
        asc_loadalign_unpack(data, reinterpret_cast<__ubuf__ Element*>(row) + offset);
        ToFloat<Fp16>(x, data, all);
        asc_mul(product, x, weightReg, all);
        if constexpr (First)
            asc_duplicate_scalar(sum, 0.0f, all);
        else
            asc_loadalign(sum, accum + offset);
        asc_add(total, sum, product, all);
        asc_storealign(accum + offset, total, all);
    }
}

}  // namespace UbxCombine::ServerDedupReduction
