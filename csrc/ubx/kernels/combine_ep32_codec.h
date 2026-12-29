#pragma once
#include <c_api/reg_compute/reg_compute.h>
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>

// Three sampled high-byte magnitudes. Each 512-byte frame closes with a generation and its complement.
namespace UbxCombine::Ep32::WaveCodec {
struct Row {
    static constexpr uint32_t elements = deep_ep::ep32_roce::bf16Hidden, width = elements;
    static constexpr uint32_t groups = width / 256U;
    static constexpr uint32_t payload = elements * 2U;
    static constexpr uint32_t palette = width + 3U * groups * 32U;
    static constexpr uint32_t body = palette + 8U + groups * 4U;
};
using Layout = deep_ep::ep32_roce::ReduceLayout;
constexpr uint32_t body = Row::body, plane = Row::groups * 32U;
constexpr uint32_t header = 32U, frameData = 504U;
constexpr uint32_t minFrames = (body + header + frameData - 1U) / frameData;
constexpr uint32_t rawFrames = Layout::memberStride / 512U;
constexpr uint32_t scratch = 10240U;
static_assert(body + Row::width + 256U + header <= scratch);

__simd_callee__ inline vector_uint8_t TakeKey(vector_uint16_t& bins)
{
    const auto lanes = asc_create_mask_b16(PAT_ALL);
    auto best = asc_reduce_max(bins, lanes);
    auto index = asc_gather(best, asc_duplicate_scalar(uint16_t(1)));
    auto id = asc_arange(int16_t(0));
    auto used = asc_eq(reinterpret_cast<vector_uint16_t&>(id), index, lanes);
    bins = asc_select(asc_duplicate_scalar(uint16_t(0)), bins, used);
    return asc_gather(reinterpret_cast<vector_uint8_t&>(best), asc_duplicate_scalar(uint8_t(2)));
}

__simd_vf__ inline void Encode(__ubuf__ uint8_t* raw, __ubuf__ uint8_t* packet, __ubuf__ uint32_t* count)
{
    const auto bytes = asc_create_mask_b8(PAT_ALL);
    const auto magnitude = asc_duplicate_scalar(uint8_t(127));
    auto bins = asc_duplicate_scalar(uint16_t(1));
    for (uint16_t i = 0; i < 2U; ++i) {
        vector_uint8_t low, high;
        asc_loadalign_deintlv(low, high, raw + i * 512U);
        asc_frequency_histogram_bin0(bins, asc_and(high, magnitude, bytes), bytes);
    }
    const auto a = TakeKey(bins);
    const auto b = TakeKey(bins);
    const auto c = TakeKey(bins);
    auto lane = asc_arange(int8_t(0));
    auto palette = asc_duplicate_scalar(uint8_t(0));
    palette = asc_select(a, palette, asc_eq_scalar(lane, int8_t(0), bytes));
    palette = asc_select(b, palette, asc_eq_scalar(lane, int8_t(1), bytes));
    palette = asc_select(c, palette, asc_eq_scalar(lane, int8_t(2), bytes));
    uint32_t len = 8U;
    asc_storealign(packet + Row::palette, palette, asc_update_mask_b8(len));
    auto* ends = reinterpret_cast<__ubuf__ uint32_t*>(packet + Row::palette + 8U);
    auto* residual = packet + body;
    vector_store_unalign stream;
    asc_squeeze_and_storeunalign_init();
    for (uint16_t i = 0; i < Row::groups; ++i) {
        vector_uint8_t lo, hi, temp;
        asc_loadalign_deintlv(lo, hi, raw + i * 512U);
        auto mag = asc_and(hi, magnitude, bytes);
        auto other = asc_ne(mag, a, bytes);
        auto bit0 = asc_and(other, asc_ne(mag, c, bytes), bytes);
        auto bit1 = asc_and(other, asc_ne(mag, b, bytes), bytes);
        auto literal = asc_and(bit0, bit1, bytes);
        auto sign = asc_lt_scalar(reinterpret_cast<vector_int8_t&>(hi), int8_t(0), bytes);
        asc_storealign(packet + i * 256U, lo, bytes);
        asc_storealign(packet + Row::width + i * 32U, sign);
        asc_storealign(packet + Row::width + plane + i * 32U, bit0);
        asc_storealign(packet + Row::width + 2U * plane + i * 32U, bit1);
        asc_squeeze_and_storeunalign(residual, temp, stream, mag, literal);
        asc_storealign_squeeze_status(ends + i);
    }
    asc_storealign_squeeze_status(count);
    asc_squeeze_and_storeunalign_finalize(residual, stream);
}

// Two words per frame would overlap payload at byte 504. Place those
// displaced pairs in the unused end of the final frame, then stamp in place.
template <bool Close>
__simd_vf__ inline void Frame(__ubuf__ uint32_t* row, uint32_t n, uint32_t epoch, uint32_t used)
{
    const auto all = asc_create_mask_b32(PAT_ALL);
    auto i = asc_arange(int32_t(0));
    auto lane = reinterpret_cast<vector_uint32_t&>(i);
    auto odd = asc_and(lane, asc_duplicate_scalar(1U), all);
    auto pair = asc_shiftright_scalar(lane, 1U, all);
    auto block = asc_shiftleft_scalar(pair, 7U, all);
    auto pos = asc_add(asc_add_scalar(block, 126U, all), odd, all);
    auto tail = asc_add_scalar(lane, n * 126U, all);
    auto live = asc_lt_scalar(lane, 2U * (n - 1U), all);
    if constexpr (Close) {
        // Initialize just the unused prefix and frame padding before saving displaced words.
        uint32_t words = header / sizeof(uint32_t);
        asc_storealign(row, asc_duplicate_scalar(0U), asc_update_mask_b32(words));
        const auto bytes = asc_create_mask_b8(PAT_ALL);
        for (uint32_t offset = used & ~31U; offset < n * frameData; offset += 256U) {
            uint32_t skip = used > offset ? used - offset : 0U;
            uint32_t end = n * frameData - offset;
            auto gap = asc_xor(asc_update_mask_b8(skip), asc_update_mask_b8(end), bytes);
            asc_storealign(reinterpret_cast<__ubuf__ uint8_t*>(row) + offset, asc_duplicate_scalar(uint8_t(0)), gap);
        }
        asc_mem_bar(VST_VLD);
        auto saved = asc_gather(row, pos, live);
        auto mark = asc_select(asc_duplicate_scalar(epoch), asc_duplicate_scalar(~epoch),
                               asc_eq_scalar(odd, 0U, all));
        mark = asc_select(asc_duplicate_scalar(~epoch ^ n), mark, asc_eq_scalar(lane, 1U, all));
        asc_mem_bar(VLD_VST);
        asc_scatter(row, saved, tail, live);
        asc_scatter(row, mark, pos, asc_lt_scalar(lane, n * 2U, all));
    } else {
        auto saved = asc_gather(row, tail, live);
        asc_mem_bar(VLD_VST);
        asc_scatter(row, saved, pos, live);
    }
}

// A strided MTE2 read yields the last 32 bytes of each frame. The first
// stamp carries the length, already decoded by the caller.
__simd_vf__ inline void CheckTags(__ubuf__ uint32_t* tags, __ubuf__ uint32_t* mismatch,
                                   uint32_t frames, uint32_t epoch)
{
    const auto all = asc_create_mask_b32(PAT_ALL);
    auto id = asc_arange(int32_t(0));
    auto lane = reinterpret_cast<vector_uint32_t&>(id);
    auto odd = asc_and(lane, asc_duplicate_scalar(1U), all);
    auto base = asc_shiftleft_scalar(asc_shiftright_scalar(lane, 1U, all), 3U, all);
    auto index = asc_add(asc_add_scalar(base, 6U, all), odd, all);
    const auto active = asc_lt_scalar(lane, frames * 2U, all);
    auto expected = asc_select(asc_duplicate_scalar(epoch), asc_duplicate_scalar(~epoch),
                               asc_eq_scalar(odd, 0U, all));
    expected = asc_select(asc_duplicate_scalar(~epoch ^ frames), expected, asc_eq_scalar(lane, 1U, all));
    auto got = asc_gather(tags, index, active);
    auto diff = asc_select(asc_duplicate_scalar(0U), asc_duplicate_scalar(1U), asc_eq(got, expected, active));
    auto any = asc_reduce_max(diff, active);
    uint32_t one = 1U;
    asc_storealign(mismatch, any, asc_update_mask_b32(one));
}

__simd_callee__ inline void LoadPalette(__ubuf__ uint8_t* packet, vector_uint8_t& p0,
                                        vector_uint8_t& p1, vector_uint8_t& p2)
{
    const auto bytes = asc_create_mask_b8(PAT_ALL);
    const uint32_t palette = reinterpret_cast<__ubuf__ uint32_t*>(packet + Row::palette)[0];
    asc_duplicate_scalar(p0, uint8_t(palette), bytes);
    asc_duplicate_scalar(p1, uint8_t(palette >> 8U), bytes);
    asc_duplicate_scalar(p2, uint8_t(palette >> 16U), bytes);
}
__simd_callee__ inline void DecodePacked256(__ubuf__ uint8_t* packet, uint32_t g, uint32_t& begin, vector_uint8_t p0,
                                            vector_uint8_t p1, vector_uint8_t p2, vector_uint8_t sign,
                                            vector_uint8_t zero, vector_uint8_t& left,
                                            vector_uint8_t& right)
{
    const auto bytes = asc_create_mask_b8(PAT_ALL);
    auto* masks = reinterpret_cast<__ubuf__ uint32_t*>(packet + Row::width);
    auto* table = reinterpret_cast<__ubuf__ uint32_t*>(packet + Row::palette);
    vector_bool negative, bit0, bit1;
    asc_loadalign(negative, masks + 8U * g);
    asc_loadalign(bit0, masks + plane / 4U + 8U * g);
    asc_loadalign(bit1, masks + 2U * plane / 4U + 8U * g);
    const auto miss = asc_and(bit0, bit1, bytes);
    vector_uint8_t residuals, positions, values, high, signs, low;
    asc_load(residuals, packet + body + begin);
    begin = table[2U + g];
    asc_unsqueeze(positions, miss);
    asc_gather(values, residuals, positions);
    asc_select(high, p1, p0, bit0);
    asc_select(high, p2, high, bit1);
    asc_select(signs, sign, zero, negative);
    high = asc_or(asc_select(values, high, miss), signs, bytes);
    asc_loadalign(low, packet + 256U * g);
    asc_intlv(left, right, low, high);
}
__simd_vf__ inline void Unpack(__ubuf__ uint8_t* src, __ubuf__ uint8_t* dst)
{
    vector_uint8_t a, b, c;
    LoadPalette(src, a, b, c);
    uint32_t offset = 0;
    for (uint16_t i = 0; i < Row::groups; ++i) {
        vector_uint8_t x, y;
        DecodePacked256(src, i, offset, a, b, c, asc_duplicate_scalar(uint8_t(128)),
                        asc_duplicate_scalar(uint8_t(0)), x, y);
        asc_storealign(dst + 512U * i, x, asc_create_mask_b8(PAT_ALL));
        asc_storealign(dst + 512U * i + 256U, y, asc_create_mask_b8(PAT_ALL));
    }
}

template <bool Unit>
__simd_callee__ inline void AddBF16x128(vector_float& even, vector_float& odd, vector_bfloat16_t data,
                                        vector_float weight)
{
    const auto mask16 = asc_create_mask_b16(PAT_ALL);
    const auto all = asc_create_mask_b32(PAT_ALL);
    vector_float x, y;
    asc_bfloat162float(x, data, mask16, ASC_POSITION_EVEN);
    asc_bfloat162float(y, data, mask16, ASC_POSITION_ODD);
    if constexpr (!Unit) {
        asc_mul(x, x, weight, all);
        asc_mul(y, y, weight, all);
    }
    asc_add(even, even, x, all);
    asc_add(odd, odd, y, all);
}
template <bool First, bool Unit>
__simd_callee__ inline void DecodeFold128(__ubuf__ float* accum, vector_bfloat16_t data, vector_float weight)
{
    vector_float even, odd;
    if constexpr (First) {
        asc_duplicate_scalar(even, 0.0f, asc_create_mask_b32(PAT_ALL));
        odd = even;
    } else {
        asc_loadalign_deintlv(even, odd, accum);
    }
    AddBF16x128<Unit>(even, odd, data, weight);
    asc_storealign_intlv(reinterpret_cast<__ubuf__ uint32_t*>(accum), reinterpret_cast<vector_uint32_t&>(even),
                         reinterpret_cast<vector_uint32_t&>(odd));
}
template <bool First, bool Unit>
__simd_callee__ inline void DecodeBody(__ubuf__ uint8_t* packet, __ubuf__ float* accum, float weight, bool packed)
{
    vector_float factors;
    asc_duplicate_scalar(factors, weight, asc_create_mask_b32(PAT_ALL));
    if (packed) {
        const auto bytes = asc_create_mask_b8(PAT_ALL);
        vector_uint8_t p0, p1, p2, sign, zero;
        LoadPalette(packet, p0, p1, p2);
        asc_duplicate_scalar(sign, uint8_t(128), bytes);
        asc_duplicate_scalar(zero, uint8_t(0), bytes);
        uint32_t begin = 0U;
        for (uint16_t g = 0; g < Row::groups; ++g) {
            const uint32_t col = 256U * g;
            vector_uint8_t left, right;
            DecodePacked256(packet, g, begin, p0, p1, p2, sign, zero, left, right);
            DecodeFold128<First, Unit>(accum + col, reinterpret_cast<vector_bfloat16_t&>(left), factors);
            DecodeFold128<First, Unit>(accum + col + 128U, reinterpret_cast<vector_bfloat16_t&>(right), factors);
        }
    } else {
        auto* raw = reinterpret_cast<__ubuf__ bfloat16_t*>(packet);
        for (uint16_t i = 0; i < 2U * Row::groups; ++i) {
            vector_bfloat16_t data;
            asc_loadalign(data, raw + 128U * i);
            DecodeFold128<First, Unit>(accum + 128U * i, data, factors);
        }
    }
}
template <bool First, bool Unit>
__simd_vf__ inline void FoldRow(__ubuf__ uint8_t* packet, __ubuf__ float* accum, float weight, bool packed)
{
    DecodeBody<First, Unit>(packet, accum, weight, packed);
}
template <bool First>
__simd_callee__ inline void DecodeFoldTwo128(__ubuf__ float* accum, vector_uint8_t a, vector_uint8_t b, vector_float wa,
                                             vector_float wb)
{
    vector_float even, odd;
    if constexpr (First) {
        asc_duplicate_scalar(even, 0.0f, asc_create_mask_b32(PAT_ALL));
        odd = even;
    } else {
        asc_loadalign_deintlv(even, odd, accum);
    }
    AddBF16x128<false>(even, odd, reinterpret_cast<vector_bfloat16_t&>(a), wa);
    AddBF16x128<false>(even, odd, reinterpret_cast<vector_bfloat16_t&>(b), wb);
    asc_storealign_intlv(reinterpret_cast<__ubuf__ uint32_t*>(accum), reinterpret_cast<vector_uint32_t&>(even),
                         reinterpret_cast<vector_uint32_t&>(odd));
}
template <bool PackedA, bool PackedB, bool First = false>
__simd_callee__ inline void DecodePairBody(__ubuf__ uint8_t* a, __ubuf__ uint8_t* b, __ubuf__ float* accum, float wa,
                                           float wb)
{
    const auto bytes = asc_create_mask_b8(PAT_ALL);
    const auto all = asc_create_mask_b32(PAT_ALL);
    vector_float weightA, weightB;
    asc_duplicate_scalar(weightA, wa, all);
    asc_duplicate_scalar(weightB, wb, all);
    vector_uint8_t a0, a1, a2, b0, b1, b2, sign, zero;
    if constexpr (PackedA) LoadPalette(a, a0, a1, a2);
    if constexpr (PackedB) LoadPalette(b, b0, b1, b2);
    asc_duplicate_scalar(sign, uint8_t(128), bytes);
    asc_duplicate_scalar(zero, uint8_t(0), bytes);
    uint32_t beginA = 0U, beginB = 0U;
    for (uint16_t g = 0; g < Row::groups; ++g) {
        const uint32_t col = 256U * g;
        vector_uint8_t aLeft, aRight, bLeft, bRight;
        if constexpr (PackedA) {
            DecodePacked256(a, g, beginA, a0, a1, a2, sign, zero, aLeft, aRight);
        } else {
            asc_loadalign(aLeft, a + 2U * col);
            asc_loadalign(aRight, a + 2U * col + 256U);
        }
        if constexpr (PackedB) {
            DecodePacked256(b, g, beginB, b0, b1, b2, sign, zero, bLeft, bRight);
        } else {
            asc_loadalign(bLeft, b + 2U * col);
            asc_loadalign(bRight, b + 2U * col + 256U);
        }
        DecodeFoldTwo128<First>(accum + col, aLeft, bLeft, weightA, weightB);
        DecodeFoldTwo128<First>(accum + col + 128U, aRight, bRight, weightA, weightB);
    }
}
template <bool PackedA, bool PackedB, bool First>
__simd_vf__ inline void DecodeAddPair(__ubuf__ uint8_t* a, __ubuf__ uint8_t* b, __ubuf__ float* accum, float wa,
                                      float wb)
{
    DecodePairBody<PackedA, PackedB, First>(a, b, accum, wa, wb);
}
}  // namespace UbxCombine::Ep32::WaveCodec
