#pragma once
#include <deep_ep/common/compiled.hpp>
#include <deep_ep/layout/ep/token.hpp>

namespace deep_ep::ep32_roce {
constexpr uint32_t qps = 8U;
constexpr uint32_t bf16Hidden = 4096U;
constexpr uint32_t shortBytes = 6144U;
// Start primary stripes before mirror consumers even when AIVs are shared.
constexpr __aicore__ __forceinline__ uint32_t ExpandRole(uint32_t task)
{
    const uint32_t phase = task / qps;
    return phase < 2U ? 2U * phase : (phase == 2U ? 3U : 1U);
}
struct Stripe { uint32_t begin, end; };
constexpr __aicore__ __forceinline__ Stripe Partition(uint32_t tokens, uint32_t qp)
{
    return {uint32_t(uint64_t(tokens) * qp / qps), uint32_t(uint64_t(tokens) * (qp + 1U) / qps)};
}
constexpr __aicore__ __forceinline__ Stripe Producer(uint32_t b, uint32_t i, uint32_t n)
{
    const uint32_t extra = b % n;
    const uint32_t begin = i * (b / n) + (i < extra ? i : extra);
    return {begin, begin + b / n + (i < extra ? 1U : 0U)};
}
// Invert the balanced Producer partition. Empty stripes depend on no core.
constexpr __aicore__ __forceinline__ uint32_t ProducerId(uint32_t t, uint32_t base, uint32_t extra)
{
    const uint32_t split = extra * (base + 1U);
    return t < split ? t / (base + 1U) : extra + (t - split) / base;
}
constexpr __aicore__ __forceinline__ Stripe Producers(Stripe s, uint32_t b, uint32_t n)
{
    if (s.begin == s.end) return {0U, 0U};
    if (b < n) return s;
    const uint32_t base = b / n, extra = b % n;
    return {ProducerId(s.begin, base, extra), ProducerId(s.end - 1U, base, extra) + 1U};
}
struct PrepackLayout {
    uint64_t rx, done, tx, ready, mirror, mirrorDone, end;
};
constexpr __aicore__ __forceinline__ PrepackLayout PlanPrepack(EpServerDedupDataLayout data, uint32_t capacity,
                                                                uint32_t senders)
{
    const uint64_t rx = data.relayOffset;
    const uint64_t done = rx + uint64_t(capacity) * data.tokenStride;
    const uint64_t tx = done + uint64_t(senders) * 512U;
    const uint64_t ready = tx + uint64_t(capacity) * data.tokenStride;
    const uint64_t mirror = DispatchDedupAlign(ready + uint64_t(senders) * 32U, 512U) + qps * 512U;
    const uint64_t mirrorDone = mirror + 2ULL * capacity * data.tokenStride;
    return {rx, done, tx, ready, mirror, mirrorDone, mirrorDone + 2U * qps * 512U};
}
constexpr __aicore__ __forceinline__ uint32_t RouteEntry(uint32_t expert, uint32_t ordinal)
{
    return expert | (ordinal << 16U);
}
constexpr __aicore__ __forceinline__ uint32_t RouteExpert(uint32_t word) { return word & 0xffffU; }
constexpr __aicore__ __forceinline__ uint32_t RouteOrdinal(uint32_t word) { return word >> 16U; }
// Match both expert and source-local ordinal. Distinct slots can target
// the same rank and a repeated expert can have multiple physical rows.
template <class Index>
__aicore__ __forceinline__ uint32_t SharedSlot(Index index, uint32_t mask, uint32_t position,
                                              uint32_t capacity, uint32_t localExperts, uint32_t rank)
{
    const uint32_t key = RouteEntry(rank * localExperts + (position / capacity) % localExperts, position % capacity);
    for (uint32_t i = 0U; mask; ++i, mask &= mask - 1U)
        if (index[2U * i] == key) return uint32_t(__builtin_ctz(mask));
    return UINT32_MAX;
}
constexpr __aicore__ __forceinline__ uint32_t WireCapacity(uint32_t world, uint32_t group, uint32_t bs, uint32_t capacity)
{
    return world == 32U && group == 8U ? capacity : bs;
}
// Each group of eight reduces to the lane with the source's low three bits.
// The two rank bits above the lane distinguish the four disjoint source sets.
constexpr __aicore__ __forceinline__ uint32_t Owner(uint32_t expertRank, uint32_t source)
{
    return (expertRank & ~7U) | (source & 7U);
}
constexpr __aicore__ __forceinline__ uint32_t Role(uint32_t rank, uint32_t source)
{
    return (rank ^ source) >> 3U;
}
constexpr __aicore__ __forceinline__ uint32_t LaneToken(uint32_t qp, uint32_t row)
{
    return (row / 8U) * 64U + qp * 8U + row % 8U;
}
constexpr __aicore__ __forceinline__ uint32_t LaneRows(uint32_t bs, uint32_t qp)
{
    const uint32_t tail = bs % 64U, first = qp * 8U;
    return bs / 64U * 8U + (tail <= first ? 0U : tail - first < 8U ? tail - first : 8U);
}
// The first aligned word of a member slot is produced by either MTE or
// WRITE_WITH_NOTIFY. Generation zero is reserved by the launch sequence.
constexpr __aicore__ __forceinline__ uint64_t MemberSignal(uint32_t epoch, uint32_t format)
{
    return uint64_t(epoch) | (uint64_t(format) << 32U);
}
constexpr __aicore__ __forceinline__ uint32_t RowBytes(bool packed)
{
    return packed ? shortBytes : bf16Hidden * 2U;
}
// All offsets are relative to the selected symmetric window. Never use a
// rank's actual BS as a pitch. Keep immutable TX records until the SQ drains.
struct ReduceLayout {
    static constexpr uint32_t rows = 512U, slots = 8U, raw = bf16Hidden * 2U;
    static constexpr uint32_t planStride = 64U * 64U;
    static constexpr uint64_t base = 3ULL << 30U;
    static constexpr uint64_t member = base;
    static constexpr uint64_t memberFlag = member + 4ULL * rows * slots * raw;
    static constexpr uint64_t halfData = memberFlag + 4ULL * rows * slots * 32U;
    static constexpr uint64_t halfFlag = halfData + 2ULL * rows * raw * 2U;
    static constexpr uint64_t routes = halfFlag + 2ULL * rows * 32U;
    static constexpr uint64_t routeFlag = routes + 4ULL * qps * planStride;
    static constexpr uint64_t tx = routeFlag + 4ULL * qps * 32U;
    static constexpr uint64_t rx = tx + rows * raw;
    static constexpr uint64_t txFlag = rx + rows * raw;
    static constexpr uint64_t rxFlag = txFlag + rows / 2U * 32U;
    static constexpr uint32_t tile = 1024U;
    static constexpr uint64_t stageStride = uint64_t(tile) * shortBytes + 512U;
    static constexpr uint64_t stage = rxFlag + rows / 2U * 32U;
    static constexpr uint64_t end = stage + 32U * stageStride;
    static constexpr __aicore__ __forceinline__ uint32_t Slot(uint32_t role, uint32_t t, uint32_t k)
    {
        return (role * rows + t) * slots + k;
    }
};
// For 56 AIVs, reducers 8..31 each cover one sender while input is in flight.
// No advance write into a later tile sharing the same stage storage.
constexpr __aicore__ __forceinline__ uint32_t AssistRows(uint32_t rows, uint32_t sender, Stripe part)
{
    const uint32_t n = part.end - part.begin;
    if (rows < 2048U || sender >= 24U || n > ReduceLayout::tile) return 0U;
    return n / 8U < 16U ? n / 8U : 16U;
}
static_assert(ReduceLayout::end <= kEpServerDedupWindowUsableBytes, "EP32 paired reduction exceeds bank");
}  // namespace deep_ep::ep32_roce
