// EP32: each half reduces on the owner's lane. Only the paired lane crosses hosts.
#pragma once
#include <c_api/atomic/scalar_atomic.h>
#include <simt_api/device_atomic_functions.h>
#include <simt_api/device_sync_functions.h>

#include <simt_api/common_functions.h>
#include <simt_api/device_functions.h>
#include <simt_api/device_warp_functions.h>
#include <ubx/kernels/combine_ep32_codec.h>
#include <ubx/kernels/combine_profile.h>
#include <ubx/kernels/ll_transport.h>
#if defined(DEEPEP_EP32_UDMA)
#include <device/gm2gm/engine/shmem_device_udma.h>
#endif

namespace UbxCombine::Ep32 {
using namespace AscendC;
namespace wire = deep_ep::ep32_roce;
using L = wire::ReduceLayout;
// EP32 doesn't use the legacy DIRECT/clear counters. Keep the private trace
// at 128 words per AIV. Only the benchmark assigns EP32 names to these slots.
namespace trace {
// Per-role aliases for slots not written by those roles.
inline constexpr auto prefix_used = prof::packed_members, frame_rows = prof::raw_members;
inline constexpr auto incremental = prof::expert_last_read;
inline constexpr auto advance = prof::partial_tokens, local_early = prof::partial_first_token;
inline constexpr auto half_multi_bytes = prof::raw_returns;
inline constexpr auto shared_bytes = prof::partial_begin, index_end = prof::partial_end;
inline constexpr auto first_assist = prof::partial_send_first;
inline constexpr auto packed_frames = prof::half_sent2, map_bytes = prof::half_sent3;
inline constexpr auto returns_bytes = prof::half_sent4;
inline constexpr auto routed = prof::half_sent5;
inline constexpr auto second_slot = prof::partial_last_token;
inline constexpr auto udma_wqes = prof::same_host_rdma_bytes;
// These fields are scoped to scatter cores. Remote reducers retain
// the original return counters in the same fixed-size trace.
inline constexpr auto late_rows = prof::raw_returns, streamed_rows = prof::packed_returns;
inline constexpr auto launch_rows = prof::merged_returns;
inline constexpr auto half_packed = prof::total_rows, half_raw = prof::members_pushed;
inline constexpr auto helper_begin = prof::direct_begin, helper_end = prof::direct_end;
inline constexpr auto helper_rows = prof::direct_rows_sent, helper_wait_ticks = prof::member_clear_ticks;
inline constexpr auto udma_first_submit = prof::partial_plan_done, udma_last_submit = prof::source_end;
inline constexpr auto stage_fence_ticks = prof::final_clear_ticks, udma_issue_ticks = prof::final_polls;
inline constexpr auto local_rows = prof::tokens, encoder_rows = prof::member_polls, reuse_ticks = prof::drain_end;
// A non-QP worker never issues RoCE. Use its unused issue slots for
// preparation timing and per-role progress. The paired SQ traces are intact.
inline constexpr auto feed_begin = prof::first_wqe, feed_end = prof::last_wqe;
inline constexpr auto feed_counts = prof::route_post, bypass = prof::quiet_begin;
inline constexpr auto exchanges = prof::rdma_packets, relay_bytes = prof::cross_host_rdma_bytes;
inline constexpr auto windows = prof::same_host_peer_mte_bytes;
inline constexpr auto remote_last = prof::half_sent4, local_first = prof::half_sent5;
inline constexpr auto qp_skip = prof::half_sent0, qp_feed = prof::half_sent1;
inline constexpr auto qp_probe = prof::half_sent2, qp_ready = prof::half_sent3;
}  // namespace trace
#if defined(DEEPEP_EP32_UDMA)
inline constexpr aclshmemx_udma_op_config_t roDefer{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_RO};
#endif

// Only the 2 KiB validity bitmap needs initialization. Every set slot has
// one writer, even for an uneven source with tokens above this rank's BS.
__simt_vf__ __launch_bounds__(256) inline void IndexRows(__ubuf__ const int32_t* triples, __ubuf__ uint32_t* index,
        __ubuf__ uint32_t* bits, uint32_t first, uint32_t n, uint32_t peer, uint32_t shard, uint32_t shards)
{
    for (uint32_t i = threadIdx.x; i < n; i += 256U) {
        const uint32_t owner = triples[i * 3U];
        if ((owner & 7U) != (peer & 7U)) continue;
        const uint32_t token = triples[i * 3U + 1U];
        const uint32_t bucket = 4U * (token >> 6U) + (3U - ((owner ^ peer) >> 3U));
        if (bucket % shards != shard) continue;
        const uint32_t slot = (token & 63U) * 8U + triples[i * 3U + 2U];
        index[bucket * 512U + slot] = first + i + 1U;
        asc_atomic_or(bits + bucket * 16U + slot / 32U, 1U << (slot & 31U));
    }
}

// Split the GM triples once between two independent readers. Histogram,
// prefix and scatter remain in UB. Job order is irrelevant: the reader
// reconstructs the original (source, token, K) slot before any addition.
__simt_vf__ __launch_bounds__(256) inline void ShardJobs(__ubuf__ const int32_t* triples,
        __ubuf__ uint32_t* jobs, uint32_t first, uint32_t count, uint32_t rank)
{
    const uint32_t t = threadIdx.x;
    if (t < 8U) jobs[t] = 0U;
    asc_syncthreads();
    for (uint32_t i = t; i < count; i += 256U)
        asc_atomic_add(jobs + ((uint32_t(triples[3U * i]) - rank) & 7U), 1U);
    asc_syncthreads();
    if (t < 32U) {
        const uint32_t size = t < 8U ? jobs[t] : 0U;
        uint32_t start = (size + 7U) & ~7U;
        for (uint32_t d = 1U; d < 8U; d <<= 1U) {
            const uint32_t prev = asc_shfl(start, int32_t((t - d) & 31U), 32);
            if (t >= d) start += prev;
        }
        if (t < 8U) {
            start += 16U - ((size + 7U) & ~7U);
            jobs[t] = (start << 16U) | size;
            jobs[8U + t] = start;
        }
    }
    asc_syncthreads();
    for (uint32_t i = t; i < count; i += 256U) {
        const uint32_t src = triples[3U * i], token = triples[3U * i + 1U];
        const uint32_t slot = ((token >> 6U) * 4U + 3U - ((src ^ rank) >> 3U)) * 512U +
                              (token & 63U) * 8U + uint32_t(triples[3U * i + 2U]);
        const uint32_t pos = asc_atomic_add(jobs + 8U + ((src - rank) & 7U), 1U);
        jobs[pos] = (slot << 17U) | (first + i);
    }
}
__simt_vf__ __launch_bounds__(256) inline void UnpackJobs(__ubuf__ const uint32_t* jobs,
        __ubuf__ uint32_t* index, __ubuf__ uint32_t* bits, uint32_t n, uint32_t which)
{
    for (uint32_t i = threadIdx.x; i < n; i += 256U) {
        const uint32_t key = jobs[i], slot = key >> 17U;
        if (which < 2U && (slot < 3U * 512U + 256U || slot / 512U % 3U != which)) continue;
        index[slot] = (key & 0x1ffffU) + 1U;
        asc_atomic_or(bits + slot / 32U, 1U << (slot & 31U));
    }
}
// MTE needs no peer directory or queue ownership. Each worker reads only
// its contiguous row slice. The descriptor keeps source role, token and K.
__simt_vf__ __launch_bounds__(256) inline void MteJobs(__ubuf__ const int32_t* triples,
        __ubuf__ uint32_t* jobs, uint32_t n, uint32_t rank)
{
    for (uint32_t base = 0; base < n; base += 256U) {
        const uint32_t i = base + threadIdx.x;
        const uint32_t owner = i < n ? triples[i * 3U] : rank;
        const uint32_t far = asc_ballot(((owner ^ rank) & 16U) != 0U);
        if (i >= n) continue;
        if (!(i & 31U)) jobs[n + i / 32U] = far;
        jobs[i] = ((owner & 7U) << 14U) | (((rank ^ owner) >> 3U) << 12U) |
                  (uint32_t(triples[i * 3U + 1U]) << 3U) | uint32_t(triples[i * 3U + 2U]);
    }
}

// Each bit represents one real source row on this lane. Construct masks
// from the received route words without another pass over the K slots.
__simt_vf__ __launch_bounds__(64) inline void SelectRows(__ubuf__ const uint32_t* routes,
        __ubuf__ uint32_t* bits, uint32_t n, uint32_t wanted)
{
    const uint32_t i = threadIdx.x;
    const uint32_t mask = asc_ballot(i < n && (routes[10U * i + 8U] & wanted));
    if (!(i & 31U)) bits[i >> 5U] = mask;
}

// Four tokens per warp. Keep the masks and producer lanes in original
// slot order, including invalid routes and duplicate expert ranks.
template <uint32_t Local>
__simt_vf__ __launch_bounds__(256) inline void PlanRoutes(__ubuf__ const int32_t* ids,
        __ubuf__ const uint32_t* weights, __ubuf__ uint32_t* rows, uint32_t n, uint32_t rank)
{
    const uint32_t lane = threadIdx.x, shift = lane & 24U, k = lane & 7U;
    // The local copy includes an aligned work counter beyond the wire image.
    if (!lane && n > 8U) rows[(n * 10U + 7U) & ~7U] = 0U;
    for (uint32_t start = 0; start < n; start += 32U) {
        const uint32_t j = start + lane / 8U;
        const uint32_t id = j < n ? uint32_t(ids[16U * j + 2U * k]) : UINT32_MAX;
        const bool valid = id < 32U * Local;
        const uint32_t peer = id / Local;
        uint32_t mask = 0U, producers = valid ? (peer & 7U) << (3U * k) : 0U;
        const uint32_t segment = (peer ^ rank) >> 3U;
        const uint32_t local = asc_ballot(valid && !segment);
        mask = (local >> shift) & 255U;
        for (uint32_t r = 1U; r < 4U; ++r)
            mask |= ((asc_ballot(valid && segment == r) >> shift) & 255U) << (8U * r);
        for (uint32_t hop = 1U; hop < 8U; hop <<= 1U)
            producers |= asc_shfl(producers, int32_t((lane & 31U) ^ hop), 32);
        if (j < n) {
            rows[10U * j + k] = weights[j * 8U + k];
            if (k == 0U) rows[10U * j + 8U] = mask;
            if (k == 1U) rows[10U * j + 9U] = producers;
        }
    }
}

// Probe eight tokens with two warps. Only published, current-generation
// records enter the cache. Missing records are retried individually.
__simt_vf__ __launch_bounds__(64) inline void Snapshot(__ubuf__ uint32_t* records,
        __ubuf__ uint32_t* formats, uint32_t count, uint32_t epoch)
{
    const uint32_t i = threadIdx.x;
    const bool ready = i < count && records[i * 8U] == epoch && records[i * 8U + 1U] == ~epoch;
    if (ready) formats[i] = records[i * 8U + 2U];
    const uint32_t bits = asc_ballot(ready);
    if (!(i & 31U)) records[512U + i / 32U] = bits;
}

// Two warps cover all K slots of eight adjacent tokens. A directory by
// itself never makes a row readable. Missing SO, local or half records are
// left for the incremental consumer, including the framed MTE path.
__simt_vf__ __launch_bounds__(64) inline void DecodeWindow(__ubuf__ uint32_t* records,
        __ubuf__ const uint32_t* routes, __ubuf__ uint32_t* slots, __ubuf__ uint32_t* offsets,
        uint32_t n, uint32_t role, uint32_t self, uint32_t epoch)
{
    const uint32_t i = threadIdx.x, row = i >> 3U, k = i & 7U;
    const bool active = row < n && (routes[row * 10U + 8U] & (1U << (role * 8U + k)));
    bool ready = false;
    uint32_t info = 0U;
    if (active) {
        const uint32_t p = (routes[row * 10U + 9U] >> (3U * k)) & 7U;
        const auto* flag = records + (p == self ? 128U + 8U * i : 8U * p);
        ready = flag[0] == epoch && flag[1] == ~epoch;
        if (ready && p == self) {
            info = flag[2];
        } else if (ready && flag[2]) {
            const auto* map = reinterpret_cast<__ubuf__ const uint64_t*>(records + 64U + 8U * p);
            ready = uint32_t(map[3] >> 32U) == epoch;
            const uint64_t bit = 1ULL << i;
            if (ready && (map[0] & bit)) {
                uint32_t offset = uint32_t(map[3]), frames = WaveCodec::firstFrame;
                #pragma unroll
                for (uint32_t b = 0; b < 3U; ++b) {
                    const uint64_t before = map[b] & (bit - 1ULL);
                    const uint32_t scale = b ? b : WaveCodec::firstFrame;
                    offset += scale * (__popc(uint32_t(before)) + __popc(uint32_t(before >> 32U)));
                    if (b && (map[b] & bit)) frames += b;
                }
                info = (offset << 8U) | frames;
            }
        }
        if (ready) slots[i] = info;
    }
    const uint32_t bits = asc_ballot(ready);
    const uint32_t missing = asc_ballot(active && !ready);
    if (!(i & 31U)) records[704U + (i >> 5U)] = bits;

    const bool owner = !(role & 1U);
    uint32_t packed = 0U;
    bool found = false;
    if (owner && i < n) {
        const auto* half = records + 640U + i * 8U;
        found = half[0] == epoch && half[1] == ~epoch;
        if (found) {
            offsets[i] = half[3];
            packed = half[2] << (4U * i);
        }
    }
    const uint32_t halves = asc_ballot(found);
    const uint32_t blocked = asc_ballot(role == 2U && i < n && !found && (routes[10U * i + 8U] >> 24U));
    #pragma unroll
    for (uint32_t d = 1U; d < 8U; d <<= 1U)
        packed |= asc_shfl(packed, int32_t((i & 31U) ^ d), 32);
    if (!i) {
        records[706] = halves | (blocked << 8U);
        records[707] = packed;
    }
    // One bit per row, computed independently in each warp.
    const uint32_t done = asc_ballot(!(missing & (255U << ((i & 3U) * 8U))));
    if (!(i & 31U)) records[708U + (i >> 5U)] = done & 15U;
}

// One generation-tagged 32 B record per group of eight tokens. A reducer
// only needs its own word and the frame count preceding it. The directory
// and payload are independent RO writes; neither one implies the other.
__simt_vf__ __launch_bounds__(32) inline void MakeDirectory(__ubuf__ const uint64_t* masks,
        __ubuf__ uint64_t* directory, uint32_t epoch)
{
    const uint32_t i = threadIdx.x, w = i & 7U;
    const uint64_t present = masks[w], low = masks[8U + w], high = masks[16U + w];
    uint32_t count = WaveCodec::firstFrame * (__popc(uint32_t(present)) + __popc(uint32_t(present >> 32U))) +
                     __popc(uint32_t(low)) + __popc(uint32_t(low >> 32U)) +
                     2U * (__popc(uint32_t(high)) + __popc(uint32_t(high >> 32U)));
    for (uint32_t d = 1U; d < 8U; d <<= 1U) {
        const uint32_t add = asc_shfl(count, int32_t((i - d) & 31U), 32);
        if (w >= d) count += add;
    }
    const uint32_t prior = asc_shfl(count, int32_t((i - 1U) & 31U), 32);
    if (i < 8U) {
        directory[4U * i] = present;
        directory[4U * i + 1U] = low;
        directory[4U * i + 2U] = high;
        directory[4U * i + 3U] = (uint64_t(epoch) << 32U) | (i ? prior : 0U);
    }
}

// A full 512-byte frame carries its own generation. Move the displaced
// eight bytes into the last frame, which always has room for the trailer.
// Raw rows use ceil(payload / 504) frames including the same trailer.
__simt_vf__ __launch_bounds__(32) inline void StampFrames(__ubuf__ uint32_t* data, uint32_t n, uint32_t epoch)
{
    const uint32_t i = threadIdx.x;
    if (n == WaveCodec::rawFrames) {
        for (uint32_t word = WaveCodec::Row::payload / 4U + i; word < n * 126U; word += 32U)
            if ((word & 127U) < 126U) data[word] = 0U;
    }
    if (i >= n) return;
    auto* tag = data + i * 128U + 126U;
    if (i + 1U < n) {
        auto* tail = data + n * 126U + i * 2U;
        const bool payload = n != WaveCodec::rawFrames || (i + 1U) * 512U <= WaveCodec::Row::payload;
        tail[0] = payload ? tag[0] : 0U;
        tail[1] = payload ? tag[1] : 0U;
    }
    tag[0] = epoch;
    tag[1] = ~epoch ^ n;
}
// One warp per active slot. Read squeeze counts in UB, stamp the rows,
// and build all three bit planes before the sender reads a single word.
__simt_vf__ __launch_bounds__(64) inline void StampBatch(__ubuf__ uint32_t* first, __ubuf__ uint32_t* second,
        __ubuf__ uint32_t* sizes, __ubuf__ uint32_t* flags, uint32_t keys, uint32_t rows, uint32_t epoch)
{
    const uint32_t i = threadIdx.x, slot = i >> 5U, lane = i & 31U;
    if (slot >= rows) return;
    const uint32_t n = WaveCodec::FrameLength(WaveCodec::body + sizes[slot * 8U]);
    if (!i) {
        uint32_t lengths = 0U;
        for (uint32_t j = 0; j < rows; ++j) {
            const uint32_t f = WaveCodec::FrameLength(WaveCodec::body + sizes[j * 8U]);
            if (f != WaveCodec::rawFrames) lengths |= f << (j * 8U);
        }
        sizes[1] = lengths;
    }
    if (n == WaveCodec::rawFrames || lane >= n) return;
    auto* row = slot ? second : first;
    auto* tag = row + lane * 128U + 126U;
    if (lane + 1U < n) {
        auto* dst = row + n * 126U + lane * 2U;
        dst[0] = tag[0];
        dst[1] = tag[1];
    }
    tag[0] = epoch;
    tag[1] = ~epoch ^ n;
    if (!lane) {
        const uint32_t key = (keys >> (slot * 9U)) & 511U, bit = 1U << (key & 31U);
        auto* word = flags + key / 32U;
        asc_atomic_or(word, bit);
        if ((n - WaveCodec::firstFrame) & 1U) asc_atomic_or(word + 16U, bit);
        if ((n - WaveCodec::firstFrame) & 2U) asc_atomic_or(word + 32U, bit);
    }
}
__simt_vf__ __launch_bounds__(32) inline void FrameMask(__ubuf__ uint32_t* flags, uint32_t epoch)
{
    const uint32_t i = threadIdx.x;
    const uint32_t n = flags[7] ^ ~epoch;
    const bool legal = (n >= WaveCodec::firstFrame && n < WaveCodec::firstFrame + 4U) || n == WaveCodec::rawFrames;
    const uint32_t misses = asc_ballot(legal && i < n &&
        (flags[8U * i + 6U] != epoch || flags[8U * i + 7U] != flags[7]));
    if (!i) flags[0] = legal && !misses ? n : 0U;
}
__simt_vf__ __launch_bounds__(32) inline void UnstampFrames(__ubuf__ uint32_t* data,
        __ubuf__ const uint32_t* last, uint32_t n)
{
    const uint32_t i = threadIdx.x;
    if (i < (n - 1U) * 2U)
        data[(i >> 1U) * 128U + 126U + (i & 1U)] = last[128U - n * 2U + i];
}

// Roles relative to the source rank: 0=source, 1=other local half,
// 2=paired RoCE endpoint, 3=other remote half. K slots retain their identity.
template <uint32_t Experts, bool Profile>
class PairedReduce {
    static constexpr uint32_t h = WaveCodec::Row::elements, rawBytes = h * 2U;
    static constexpr uint32_t rawFrames = WaveCodec::rawFrames;
    static constexpr uint32_t lanes = wire::qps;
    static constexpr uint32_t groupCores = 4U * lanes;
    const __gm__ UbxTransport::Args* args_;
    StageProfile<Profile>* p_;
    uint32_t rank_, epoch_, q_, bs_, issued_ = 0U;
    uint64_t bank_;
    wire::Lane lane_{};
    uint32_t width_ = h, activeBs_ = 0U;
    GM_ADDR expert_;
    GM_ADDR output_;
    GM_ADDR weights_;
    GM_ADDR ids_;
    GM_ADDR triples_;
    GM_ADDR counts_;
    LocalTensor<uint8_t> ub_, a_, b_, packet_, routes_, scratch_;
    LocalTensor<uint32_t> tag_, status_;
    LocalTensor<float> sum_;

    template <HardEvent E>
    __aicore__ inline void Fence() { UbxTransport::Sync<E>(0U); }

    __aicore__ inline GlobalTensor<uint8_t> Gm(uint32_t peer, uint64_t off)
    {
        return UbxTransport::Tensor(args_->peerMems[peer] + bank_ + off, true);
    }
    // Poll control lines uncached. Payload is immutable once its tag is visible.
    __aicore__ inline GlobalTensor<uint8_t> Payload(uint32_t peer, uint64_t off)
    {
        return UbxTransport::Tensor(args_->peerMems[peer] + bank_ + off);
    }
    __aicore__ inline __ubuf__ uint8_t* Ptr(LocalTensor<uint8_t> x)
    {
        return reinterpret_cast<__ubuf__ uint8_t*>(x.GetPhyAddr());
    }
    __aicore__ inline __ubuf__ float* Accum()
    {
        return reinterpret_cast<__ubuf__ float*>(sum_.GetPhyAddr());
    }
    __aicore__ inline void WaveEnd(prof::Field base, uint32_t wave)
    {
        if constexpr (Profile) p_->Mark(static_cast<prof::Field>(uint32_t(base) + wave));
    }
    __aicore__ inline uint32_t Observed(uint64_t offset, prof::Field ticks)
    {
        const uint64_t begin = p_->Clock();
        const uint32_t value = Await(offset);
        p_->Elapsed(ticks, begin);
        return value;
    }
    // Tags occupy separate lines from payload, and carry the format and generation.
    // MTE3 must finish the local body before either MTE or RoCE can publish it.
    __aicore__ inline void Publish(uint32_t peer, uint64_t off, uint32_t value, uint32_t offset = 0U,
                                  uint32_t slot = 0U)
    {
        Fence<HardEvent::MTE3_S>();
        auto marker = tag_[slot * 8U];
        marker.SetValue(0, epoch_);
        marker.SetValue(1, ~epoch_);
        marker.SetValue(2, value);
        marker.SetValue(3, offset);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(peer, off), marker.template ReinterpretCast<uint8_t>(), 32U);
    }
    __aicore__ inline uint32_t Await(uint64_t off)
    {
        auto src = Gm(rank_, off);
        do {
            Fence<HardEvent::S_MTE2>();
            DataCopy(status_.template ReinterpretCast<uint8_t>(), src, 32U);
            Fence<HardEvent::MTE2_S>();
        } while (status_.GetValue(0) != epoch_ || status_.GetValue(1) != ~epoch_);
        return status_.GetValue(2);
    }
    __aicore__ inline uint32_t PackedFrames(uint32_t misses)
    {
        const uint32_t frames = (WaveCodec::body + misses + 511U) >> 9U;
        return frames > 1U && frames * 512U < rawBytes ? frames : 0U;
    }
    __aicore__ inline uint32_t Encode(LocalTensor<uint8_t> raw, LocalTensor<uint8_t> packet, uint32_t next)
    {
        const uint64_t begin = p_->Clock();
        // The receipt probe uses status_[0..7]. Keep the codec result
        // independent so MTE2 can fetch the next head during this VF.
        WaveCodec::Encode<false>(Ptr(raw), Ptr(packet), reinterpret_cast<__ubuf__ uint32_t*>(status_.GetPhyAddr()) + 32U);
        SetFlag<HardEvent::V_S>(6U);
        if (next != UINT32_MAX) FindReturn(next);
        WaitFlag<HardEvent::V_S>(6U);
        p_->Elapsed(prof::encode_ticks, begin);
        return PackedFrames(status_.GetValue(32U));
    }
    // Scatter and startup helpers own the same arena at different times.
    // Three raw/encoded pairs occupy [0, 55296), below the public SQ scratch.
    static constexpr uint32_t slots = 3U, codecStride = L::raw + 10240U;
    static constexpr uint32_t firstLocal = 2U;
    uint32_t storing_ = 0U;
    __aicore__ inline LocalTensor<uint8_t> Raw(uint32_t s) { return ub_[s == 3U ? tableUb : s * codecStride]; }
    __aicore__ inline LocalTensor<uint8_t> Packet(uint32_t s) { return Raw(s)[L::raw]; }
    __aicore__ inline LocalTensor<uint32_t> Format(uint32_t s) { return status_[8U * (s + 1U)]; }
    template<bool Dense>
    __aicore__ inline void IssueCodec(uint32_t row, uint32_t s)
    {
        if (storing_ & (1U << s)) {
            const uint64_t start = p_->Clock();
            WaitFlag<HardEvent::MTE3_MTE2>(s);
            p_->Elapsed(trace::reuse_ticks, start);
            storing_ &= ~(1U << s);
        }
        p_->First(prof::expert_first_read);
        auto raw = Raw(s);
        DataCopy(raw, UbxTransport::Tensor(expert_ + uint64_t(row) * rawBytes), rawBytes);
        UbxTransport::Sync<HardEvent::MTE2_V>(s);
        WaveCodec::Encode<!Dense>(Ptr(raw), Ptr(Packet(s)), reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr()));
        if constexpr (!Dense) SetFlag<HardEvent::V_S>(s);
        p_->Add(prof::expert_read_bytes, rawBytes);
        p_->Add(trace::encoder_rows);
    }
    static constexpr uint32_t maxRows = 1024U;
    static constexpr uint32_t indexUb = 65536U, bitsUb = 131072U, tableUb = 135168U;
    static constexpr uint32_t formatUb = 133120U;
    static_assert(tableUb + 2U * maxRows * 12U <= 160U * 1024U);
    __aicore__ inline uint32_t Peer(uint32_t i) { return (rank_ & ~7U) | ((rank_ + i) & 7U); }
    __aicore__ inline uint32_t Queue()
    {
        const uint32_t core = GetBlockIdx();
        return core >= groupCores ? core - groupCores : core;
    }
    __aicore__ inline uint64_t Tx(uint32_t peer, uint32_t g)
    {
        return L::stage + L::Directory(peer, g) * L::denseStride;
    }
    __aicore__ inline uint64_t Rx(uint32_t peer, uint32_t g)
    {
        return L::dense + L::Directory(peer, g) * L::denseStride;
    }
    __aicore__ inline uint64_t TxTag(uint32_t peer, uint32_t g)
    {
        return L::txDirectory + L::Directory(peer, g) * L::directoryBytes;
    }
    __aicore__ inline uint64_t RxTag(uint32_t peer, uint32_t g)
    {
        return L::rxDirectory + L::Directory(peer, g) * L::directoryBytes;
    }
    __aicore__ inline LocalTensor<uint32_t> Index() { return ub_[indexUb].template ReinterpretCast<uint32_t>(); }
    __aicore__ inline LocalTensor<uint64_t> Bits(uint32_t g)
    {
        return ub_[bitsUb + g * 64U].template ReinterpretCast<uint64_t>();
    }
    __aicore__ inline LocalTensor<uint64_t> Formats()
    {
        return ub_[formatUb].template ReinterpretCast<uint64_t>();
    }
    __aicore__ inline void BuildIndex(uint32_t rows, uint32_t i, uint32_t shards)
    {
        constexpr uint32_t groups = L::groups;
        const uint32_t peer = Peer(i);
        auto index = Index();
        auto* dst = reinterpret_cast<__ubuf__ uint32_t*>(index.GetPhyAddr());
        GlobalTensor<int32_t> triples;
        triples.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        auto flags = ub_[bitsUb].template ReinterpretCast<uint32_t>();
        Duplicate(flags, 0U, groups * 16U);
        const uint32_t chunks = (rows + maxRows - 1U) / maxRows;
        for (uint32_t chunk = 0; chunk < chunks; ++chunk) {
            const uint32_t s = chunk & 1U, first = chunk * maxRows;
            const uint32_t n = rows - first < maxRows ? rows - first : maxRows;
            auto table = ub_[tableUb + s * maxRows * 12U].template ReinterpretCast<int32_t>();
            if (chunk >= 2U) WaitFlag<HardEvent::V_MTE2>(s);
            DataCopyPad(table, triples[first * 3U], {1U, n * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
            Fence<HardEvent::MTE2_V>();
            if (!chunk) PipeBarrier<PIPE_V>();
            asc_vf_call<IndexRows>(dim3(256), reinterpret_cast<__ubuf__ const int32_t*>(table.GetPhyAddr()),
                                   dst, reinterpret_cast<__ubuf__ uint32_t*>(flags.GetPhyAddr()), first, n, peer, i / 8U, shards);
            if (chunk + 2U < chunks) SetFlag<HardEvent::V_MTE2>(s);
        }
        Fence<HardEvent::V_S>();
    }
    __aicore__ inline void ReleaseSlots()
    {
        while (storing_) {
            WaitFlag<HardEvent::MTE3_MTE2>(uint32_t(__builtin_ctz(storing_)));
            storing_ &= storing_ - 1U;
        }
    }
    __aicore__ inline void CountLink(uint32_t peer, uint32_t bytes)
    {
        const bool fm = (rank_ ^ peer) < 4U;
        p_->First(fm ? prof::fm_first : prof::clos_first);
        p_->Last(fm ? prof::fm_last : prof::clos_last);
        p_->Add(fm ? prof::fm_bytes : prof::clos_bytes, bytes);
    }
    __aicore__ inline uint32_t ExpertRows()
    {
        auto count = status_.template ReinterpretCast<int32_t>();
        GlobalTensor<int32_t> prefix;
        prefix.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(counts_));
        DataCopyPad(count, prefix[Experts - 1U], {1U, 4U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
        Fence<HardEvent::MTE2_S>();
        return uint32_t(count.GetValue(0));
    }
    __aicore__ inline uint32_t Key(uint32_t group, uint32_t bit)
    {
        return (3U - (group & 3U)) * 4096U + (group >> 2U) * 512U + bit;
    }
    // The next MTE2 read starts before the previous payload is released.
    // Its two UB buffers are disjoint from the scatter and codec tables.
    uint32_t directPeer_ = UINT32_MAX, directKey_ = 0U, directSlot_ = 0U;
    __aicore__ inline void FlushDirect()
    {
        if (directPeer_ == UINT32_MAX) return;
        WaitFlag<HardEvent::MTE3_S>(4U);
        auto record = tag_[8U + 8U * directSlot_];
        record.SetValue(0, epoch_);
        record.SetValue(1, ~epoch_);
        record.SetValue(2, 0U);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(directPeer_, L::memberFlag + directKey_ * 32U), record.template ReinterpretCast<uint8_t>(), 32U);
        directPeer_ = UINT32_MAX;
    }
    // The first 32 token IDs go directly to their final slots. This rule
    // depends on the source token alone, even if ranks have different BS.
    __aicore__ inline void Direct(uint32_t peer, uint32_t key, uint32_t row)
    {
        if (peer == rank_) {
            Publish(rank_, L::memberFlag + key * 32U, firstLocal + row);
            p_->Add(trace::local_rows);
        } else {
            p_->First(prof::expert_first_read);
            auto rowData = ub_[tableUb + 6144U + directSlot_ * L::raw];
            DataCopy(rowData, UbxTransport::Tensor(expert_ + uint64_t(row) * rawBytes), rawBytes);
            FlushDirect();
            Fence<HardEvent::MTE2_MTE3>();
            DataCopy(Gm(peer, L::member + key * L::raw), rowData, rawBytes);
            SetFlag<HardEvent::MTE3_S>(4U);
            directSlot_ ^= 1U;
            directPeer_ = peer;
            directKey_ = key;
            p_->Add(prof::expert_read_bytes, rawBytes);
            p_->Add(prof::raw_members);
            p_->Add(prof::same_host_peer_mte_bytes, rawBytes + 32U);
            CountLink(peer, rawBytes + 32U);
        }
        p_->Add(prof::members_pushed);
    }
    static constexpr uint32_t signalOffset = 192U, prefixOffset = 512U, helperOffset = 224U;
    static constexpr uint32_t rxMaps = 158720U;
    static_assert(tableUb + 65U * 320U + 128U <= rxMaps);
    static_assert(rxMaps + lanes * signalOffset <= 160U * 1024U);
    static constexpr uint32_t mapOffset = 256U, mapBytes = 8U * 32U;
    struct DenseSize {
        uint32_t rows = 0U, frames = 0U;
        __aicore__ inline uint32_t MapBytes() const { return rows ? mapBytes : 0U; }
        __aicore__ inline uint32_t Bytes() const { return frames * 512U; }
    };
    __aicore__ inline void SendFrame(uint32_t desc, uint32_t s)
    {
        const uint32_t peer = (rank_ & ~7U) | (desc >> 14U), key = desc & 16383U;
        const uint64_t start = p_->Clock();
        WaitFlag<HardEvent::V_S>(s);
        const uint32_t frames = WaveCodec::FrameLength(WaveCodec::body + Format(s).GetValue(0));
        p_->Elapsed(prof::encode_ticks, start);
        auto data = frames == rawFrames ? Raw(s) : Packet(s);
        asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(data.GetPhyAddr()), frames, epoch_);
        Fence<HardEvent::V_MTE3>();
        DataCopy(Gm(peer, L::frames + uint64_t(key) * L::frameStride), data, frames * 512U);
        SetFlag<HardEvent::MTE3_MTE2>(s);
        storing_ |= 1U << s;
        CountLink(peer, frames * 512U);
        p_->Add(frames == rawFrames ? prof::raw_members : prof::packed_members);
        p_->Add(prof::same_host_peer_mte_bytes, frames * 512U);
        p_->Add(prof::members_pushed);
        WaveEnd(prof::member_seen0, (key >> 9U) & 7U);
    }
    __aicore__ inline void MteRows(uint32_t rows, uint32_t i, uint32_t senders)
    {
        const auto part = wire::Producer(rows, i, senders);
        GlobalTensor<int32_t> triples;
        triples.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        auto table = ub_[indexUb].template ReinterpretCast<int32_t>();
        auto jobs = ub_[indexUb + maxRows * 12U].template ReinterpretCast<uint32_t>();
        uint32_t desc[slots], queued = 0U, sent = 0U;
        for (uint32_t first = part.begin; first < part.end; first += maxRows) {
            const uint32_t n = part.end - first < maxRows ? part.end - first : maxRows;
            DataCopyPad(table, triples[first * 3U], {1U, n * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
            if (n > 8U) {
                Fence<HardEvent::MTE2_V>();
                asc_vf_call<MteJobs>(dim3(256), reinterpret_cast<__ubuf__ const int32_t*>(table.GetPhyAddr()),
                                     reinterpret_cast<__ubuf__ uint32_t*>(jobs.GetPhyAddr()), n, rank_);
                Fence<HardEvent::V_S>();
            } else Fence<HardEvent::MTE2_S>();
            p_->Mark(trace::index_end);
            // The bitmap comes from the existing SIMT unpack. Consume
            // remote sources before local ones without sorting or moving rows.
            uint32_t r = 0U, bits = 0U, word = 0U;
            const uint32_t words = (n + 31U) / 32U;
            for (uint32_t step = 0U; step < n; ++step) {
                uint32_t job;
                if (n > 8U) {
                    while (!bits) {
                        const uint32_t w = word < words ? word : word - words;
                        bits = jobs.GetValue(n + w);
                        if (word >= words) {
                            bits = ~bits;
                            if (w + 1U == words) bits &= UINT32_MAX >> ((0U - n) & 31U);
                        }
                        ++word;
                    }
                    r = ((word <= words ? word : word - words) - 1U) * 32U + __builtin_ctz(bits);
                    bits &= bits - 1U;
                    job = jobs.GetValue(r);
                } else {
                    r = step;
                    const uint32_t src = table.GetValue(3U * r);
                    job = ((src & 7U) << 14U) | L::Slot(wire::Role(rank_, src), table.GetValue(3U * r + 1U),
                                                       table.GetValue(3U * r + 2U));
                }
                const uint32_t peer = (rank_ & ~7U) | (job >> 14U);
                if (h < 1024U || peer == rank_ || (job & 4095U) < 256U) {
                    Direct(peer, job & 16383U, first + r);
                    continue;
                }
                if (queued - sent == slots) {
                    SendFrame(desc[sent % slots], sent % slots);
                    ++sent;
                }
                desc[queued % slots] = job;
                IssueCodec<false>(first + r, queued++ % slots);
            }
        }
        for (; sent < queued; ++sent) SendFrame(desc[sent % slots], sent % slots);
        ReleaseSlots();
    }
#if defined(DEEPEP_EP32_UDMA)
    __aicore__ inline void WriteDirectory(uint64_t tx)
    {
        auto directory = ub_[formatUb + mapOffset];
        Fence<HardEvent::S_V>();
        asc_vf_call<MakeDirectory>(dim3(32), reinterpret_cast<__ubuf__ const uint64_t*>(Ptr(ub_[formatUb])),
                                  reinterpret_cast<__ubuf__ uint64_t*>(Ptr(directory)), epoch_);
        Fence<HardEvent::V_MTE3>();
        DataCopy(Gm(rank_, tx + mapOffset), directory, mapBytes);
    }
    // Two ping-pong pairs. Slot 3 reuses the triple tile after indexing.
    struct Batch { uint32_t keys = 0U, size = 0U; };
    __aicore__ inline Batch IssuePair(uint32_t group, uint32_t base, uint32_t& word, uint32_t& queued,
                                     uint64_t& todo)
    {
        auto bits = Bits(group);
        Batch batch;
        while (batch.size < 2U && queued < L::denseRows) {
            while (word < 8U && !todo)
                if (++word < 8U) todo = bits.GetValue(word);
            if (word == 8U) break;
            const uint32_t pos = word * 64U + uint32_t(__builtin_ctzll(todo));
            todo &= todo - 1U;
            batch.keys |= pos << (9U * batch.size);
            IssueCodec<true>(Index().GetValue(group * 512U + pos) - 1U, base + batch.size);
            ++batch.size;
            ++queued;
        }
        return batch;
    }
    __aicore__ inline void RollPayload(uint32_t peer, uint32_t group, uint32_t begin, uint32_t bytes)
    {
        auto* src = args_->peerMems[rank_] + bank_ + Tx(peer, group) + begin;
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + Rx(rank_, group) + begin);
        const uint64_t start = p_->Clock();
        Fence<HardEvent::MTE3_S>();
        aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_RO>(
            dst, src, Ptr(scratch_), bytes, peer, Queue(), EVENT_ID5);
        p_->Last(trace::udma_last_submit);
        p_->Elapsed(trace::udma_issue_ticks, start);
        p_->Add(trace::udma_wqes);
        p_->Add(prof::udma_batches);
    }
    __aicore__ inline DenseSize EncodeGroup(uint32_t peer, uint32_t group, uint32_t prefix, DenseSize& submitted)
    {
        const uint64_t target = Tx(peer, group);
        uint32_t word = 0U, queued = 0U, base = 0U;
        uint64_t todo = Bits(group).GetValue(0);
        DenseSize packed;
        Duplicate(ub_[formatUb].template ReinterpretCast<uint32_t>(), 0U, 48U);
        auto current = IssuePair(group, base, word, queued, todo);
        while (current.size) {
            PipeBarrier<PIPE_V>();
            asc_vf_call<StampBatch>(dim3(current.size * 32U), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base + 1U))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Format(base).GetPhyAddr()),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(ub_[formatUb])), current.keys, current.size, epoch_);
            SetFlag<HardEvent::V_S>(4U);
            SetFlag<HardEvent::V_MTE3>(4U);
            // Queue the next two GM loads and VFs before reading this pair.
            const auto next = IssuePair(group, base ^ 2U, word, queued, todo);
            const uint64_t start = p_->Clock();
            WaitFlag<HardEvent::V_S>(4U);
            const uint32_t lengths = Format(base).GetValue(1);
            p_->Elapsed(prof::encode_ticks, start);
            WaitFlag<HardEvent::V_MTE3>(4U);
            for (uint32_t offset = 0U; offset < current.size; ++offset) {
                const uint32_t frames = (lengths >> (offset * 8U)) & 255U;
                if (!frames) continue;
                const uint32_t slot = base + offset;
                DataCopy(Payload(rank_, target + packed.Bytes()), Packet(slot), frames * 512U);
                ++packed.rows;
                packed.frames += frames;
                SetFlag<HardEvent::MTE3_MTE2>(slot);
                storing_ |= 1U << slot;
            }
            if (prefix && next.size && packed.rows - submitted.rows >= (submitted.rows ? 8U : prefix)) {
                if (!submitted.rows) {
                    const uint64_t tx = TxTag(peer, group) + prefixOffset;
                    WriteDirectory(tx);
                    aclshmemx_submit_state_t state{};
                    uint32_t pending = 0U;
                    SubmitDense(peer, group, tx, 0U, packed, true, state, pending);
                } else {
                    RollPayload(peer, group, submitted.Bytes(), packed.Bytes() - submitted.Bytes());
                }
                p_->Add(trace::streamed_rows, packed.rows - submitted.rows);
                p_->First(prof::partial_send_first);
                p_->Last(prof::partial_send_last);
                submitted = packed;
            }
            current = next;
            base ^= 2U;
        }
        if (packed.rows) WriteDirectory(TxTag(peer, group));
        return packed;
    }
    static constexpr uint32_t shardRows = L::shardRows, shardStride = L::shardStride;
    __aicore__ inline void ProduceIndex(uint32_t rows, uint32_t reader)
    {
        const auto part = wire::Producer(rows, reader, 2U);
        GlobalTensor<int32_t> src;
        src.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        auto table = ub_[indexUb].template ReinterpretCast<int32_t>();
        auto jobs = ub_.template ReinterpretCast<uint32_t>();
        uint64_t at = L::sharedIndex + reader * shardStride;
        for (uint32_t first = part.begin; first < part.end; first += shardRows, at += 2U * shardStride) {
            const uint32_t n = part.end - first < shardRows ? part.end - first : shardRows;
            DataCopyPad(table, src[first * 3U], {1U, n * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<ShardJobs>(dim3(256), reinterpret_cast<__ubuf__ const int32_t*>(table.GetPhyAddr()),
                reinterpret_cast<__ubuf__ uint32_t*>(jobs.GetPhyAddr()), first, n, rank_);
            const uint32_t bytes = ((n + 16U + 56U + 7U) & ~7U) * 4U;
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(rank_, at), ub_, bytes);
            Publish(rank_, at + shardStride - 32U, n);
            p_->Add(trace::shared_bytes, bytes);
        }
        p_->Mark(trace::index_end);
    }
    __aicore__ inline void ReadIndex(uint32_t rows, uint32_t lane, uint32_t which)
    {
        auto flags = ub_[bitsUb].template ReinterpretCast<uint32_t>();
        Duplicate(flags, 0U, L::groups * 16U);
        const uint32_t shards = (rows + shardRows * 2U - 1U) / (shardRows * 2U);
        auto jobs = ub_[tableUb];
        for (uint32_t j = 0; j < 2U * shards; ++j) {
            const uint32_t tile = j ^ (lane & 1U);
            if ((tile / 2U) * shardRows >= (rows + 1U - (tile & 1U)) / 2U) continue;
            const uint64_t at = L::sharedIndex + tile * shardStride;
            Observed(at + shardStride - 32U, trace::helper_wait_ticks);
            DataCopy(status_.template ReinterpretCast<uint8_t>(), Gm(rank_, at), 32U);
            Fence<HardEvent::MTE2_S>();
            const uint32_t desc = status_.GetValue(lane), n = desc & 65535U;
            if (!n) continue;
            DataCopy(jobs, Gm(rank_, at + (desc >> 16U) * 4U), (n + 7U) / 8U * 32U);
            Fence<HardEvent::MTE2_V>();
            PipeBarrier<PIPE_V>();
            asc_vf_call<UnpackJobs>(dim3(256), reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(jobs)),
                                   reinterpret_cast<__ubuf__ uint32_t*>(Ptr(ub_[indexUb])),
                                   reinterpret_cast<__ubuf__ uint32_t*>(flags.GetPhyAddr()), n, which);
            if (j + 1U < 2U * shards) Fence<HardEvent::V_MTE2>();
        }
        Fence<HardEvent::V_S>();
    }
    __aicore__ inline void Assist(uint32_t i, uint32_t rows)
    {
        const uint32_t lane = i & 7U;
        if (!lane) {
            ProduceIndex(rows, i / 8U);
            return;
        }
        const uint32_t first = 3U + i / 8U, groups = L::groups;
        p_->Mark(trace::helper_begin);
        ReadIndex(rows, lane, i / 8U);
        p_->Mark(trace::index_end);
        const uint32_t peer = Peer(i);
        for (uint32_t order = 0; order < groups; ++order) {
            const uint32_t g = wire::MemberOrder(order);
            if (g < first || (g - first) % 3U) continue;
            DenseSize submitted;
            uint32_t count = 0U;
            for (uint32_t w = 0U; w < 8U; ++w) count += __builtin_popcountll(Bits(g).GetValue(w));
            if (!count) continue;
            const auto packed = EncodeGroup(peer, g, 0U, submitted);
            if (packed.rows && packed.rows < count)
                DataCopy(Gm(rank_, TxTag(peer, g)), ub_[formatUb], 64U);
            Publish(rank_, TxTag(peer, g) + helperOffset, packed.rows, packed.frames);
            p_->First(trace::first_assist);
            p_->Add(trace::helper_rows, packed.rows);
        }
        ReleaseSlots();
        Fence<HardEvent::MTE3_S>();
        p_->Mark(trace::helper_end);
    }
    __aicore__ inline void QueueData(uint32_t peer, uint64_t off, GM_ADDR src, uint32_t bytes,
                                aclshmemx_submit_state_t& state, uint32_t& pending)
    {
        const uint32_t qp = Queue();
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + off);
        const uint64_t start = p_->Clock();
        if (++pending == 8U) {
            p_->First(trace::udma_first_submit);
            aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_RO>(
                dst, src, Ptr(scratch_), bytes, peer, qp, EVENT_ID5, aclshmemx_submit_t(state));
            pending = 0U;
            p_->Add(prof::udma_batches);
        } else {
            aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, roDefer>(
                dst, src, Ptr(scratch_), bytes, peer, qp, EVENT_ID5, aclshmemx_defer_t(state));
        }
        p_->Add(trace::udma_wqes);
        p_->Elapsed(trace::udma_issue_ticks, start);
    }
    __aicore__ inline void Signal(uint32_t peer, uint64_t tx, uint64_t rx, uint32_t bytes,
                                 aclshmemx_submit_state_t& state)
    {
        const uint64_t start = p_->Clock();
        p_->First(trace::udma_first_submit);
        aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_SO>(
            UbxTransport::RemoteAddress(args_, peer, bank_ + rx), args_->peerMems[rank_] + bank_ + tx,
            Ptr(scratch_), bytes, peer, Queue(), EVENT_ID5, aclshmemx_submit_t(state));
        p_->Last(trace::udma_last_submit);
        p_->Elapsed(trace::udma_issue_ticks, start);
        p_->Add(prof::udma_batches);
        p_->Add(trace::udma_wqes);
    }
    __aicore__ inline void SubmitDense(uint32_t peer, uint32_t g, uint64_t tx, uint32_t submitted,
                                      DenseSize packed, bool prefix, aclshmemx_submit_state_t& state, uint32_t& pending)
    {
        auto* local = args_->peerMems[rank_] + bank_;
        const uint64_t rx = RxTag(rank_, g) + (prefix ? prefixOffset : 0U);
        auto marker = ub_[formatUb + signalOffset].template ReinterpretCast<uint32_t>();
        marker.SetValue(0, epoch_);
        marker.SetValue(1, ~epoch_);
        marker.SetValue(2, packed.MapBytes());
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(rank_, tx + signalOffset), ub_[formatUb + signalOffset], 32U);
        // Defer the descriptor pair while the marker is being stored.
        // A full public batch rings its own DB, so fence first if either
        // descriptor would close the batch. The ready remains on this SQ.
        const bool full = packed.rows && pending >= 6U;
        if (full) Fence<HardEvent::MTE3_S>();
        if (packed.rows) {
            QueueData(peer, rx + mapOffset, local + tx + mapOffset, mapBytes, state, pending);
            if (packed.Bytes() > submitted)
                QueueData(peer, Rx(rank_, g) + submitted, local + Tx(peer, g) + submitted,
                          packed.Bytes() - submitted, state, pending);
        }
        const uint64_t before = p_->Clock();
        if (!full) Fence<HardEvent::MTE3_S>();
        p_->Elapsed(trace::stage_fence_ticks, before);
        Signal(peer, tx + signalOffset, rx + signalOffset, 32U, state);
    }
    __aicore__ inline void SendGroup(uint32_t peer, uint32_t g, uint32_t n, bool helper)
    {
        const uint64_t tx = TxTag(peer, g);
        DenseSize packed, submitted;
        if (helper) {
            // A late producer only writes its private stage and ticket.
            // Commit raw immediately on a miss. Never wait or issue twice.
            if (Probe(tx + helperOffset, trace::helper_wait_ticks)) {
                packed.rows = status_.GetValue(2);
                packed.frames = status_.GetValue(3);
            } else p_->Add(trace::late_rows, n);
            if (packed.rows && packed.rows < n) {
                DataCopy(ub_[formatUb], Gm(rank_, tx), 64U);
                Fence<HardEvent::MTE2_S>();
            }
        } else if (g < 3U) {
            // Start remote-half, paired and local-half traffic straight
            // from the expert tensor while helpers prepare the next groups.
            p_->Add(trace::launch_rows, n);
        } else {
            const uint32_t prefix = n < 8U ? 0U : n < 16U ? n / 2U : 8U;
            packed = EncodeGroup(peer, g, prefix, submitted);
        }
        aclshmemx_submit_state_t state{};
        uint32_t pending = 0U;
        if (packed.rows < n) {
            for (uint32_t w = 0U; w < 8U; ++w) {
                uint64_t raw = Bits(g).GetValue(w);
                if (packed.rows) raw &= ~Formats().GetValue(w);
                while (raw) {
                    const uint32_t pos = w * 64U + uint32_t(__builtin_ctzll(raw));
                    raw &= raw - 1U;
                    const uint32_t row = Index().GetValue(g * 512U + pos) - 1U;
                    auto* source = expert_ + uint64_t(row) * rawBytes;
                    QueueData(peer, L::member + Key(g, pos) * L::raw, source, rawBytes, state, pending);
                }
            }
        }
        const uint32_t bytes = packed.Bytes() + (n - packed.rows) * rawBytes + packed.MapBytes() +
                               32U + (submitted.rows ? submitted.MapBytes() + 32U : 0U);
        SubmitDense(peer, g, tx, submitted.Bytes(), packed, false, state, pending);
        p_->Add(prof::udma_rows, n);
        p_->Add(prof::udma_bytes, bytes);
        CountLink(peer, bytes);
        p_->Add(prof::raw_members, n - packed.rows);
        p_->Add(prof::packed_members, packed.rows);
        p_->Add(prof::members_pushed, n);
        p_->Add(trace::packed_frames, packed.frames);
        p_->Add(trace::map_bytes, packed.MapBytes() + submitted.MapBytes());
        if constexpr (Profile) {
            if (g & 2U) p_->First(trace::local_first);
            else p_->Last(trace::remote_last);
        }
        WaveEnd(prof::member_seen0, g >> 2U);
    }

    __aicore__ inline void Scatter(uint32_t rows, uint32_t i)
    {
        const uint32_t peer = Peer(i);
        const bool team = GetBlockNum() == 56U;
        if (team && i >= lanes) {
            Assist(i - lanes, rows);
            return;
        }
        const uint32_t shards = team ? 1U : (GetBlockNum() - groupCores + 7U - (i & 7U)) / lanes;
        if (team) ReadIndex(rows, i, 2U);
        else BuildIndex(rows, i, shards);
        p_->Mark(trace::index_end);
        bool posted = false;
        for (uint32_t order = i / 8U; order < L::groups; order += shards) {
            const uint32_t g = team ? wire::MemberOrder(order) : order;
            auto bits = Bits(g);
            uint32_t n = 0U;
            for (uint32_t w = 0; w < 8U; ++w) {
                uint64_t active = bits.GetValue(w);
                if (!active) continue;
                if (h < 1024U || peer == rank_ || (g < 4U && w < 4U)) {
                    bits.SetValue(w, 0ULL);
                    while (active) {
                        const uint32_t pos = w * 64U + uint32_t(__builtin_ctzll(active));
                        active &= active - 1U;
                        Direct(peer, Key(g, pos), Index().GetValue(g * 512U + pos) - 1U);
                    }
                } else {
                    n += uint32_t(__builtin_popcountll(active));
                }
            }
            if (n) {
                FlushDirect();
                SendGroup(peer, g, n, team && g >= 3U && g % 3U != 2U);
                posted = true;
            }
        }
        FlushDirect();
        ReleaseSlots();
        if (posted) {
            p_->First(prof::direct_ready_first);
            const uint64_t start = p_->Clock();
            aclshmemx_udma_qp_quiet(peer, Queue());
            p_->Elapsed(prof::udma_quiet_ticks, start);
            p_->Add(prof::udma_quiets);
            p_->Last(prof::direct_ready_last);
        }
    }
#endif
    __aicore__ inline void SendRows(uint32_t limit)
    {
        const uint32_t rows = ExpertRows();
        if (rows > limit) { Trap(); return; }
        p_->Set(prof::total_rows, rows);
        p_->Mark(prof::push_begin);
        const uint32_t senders = GetBlockNum() - groupCores, i = GetBlockIdx() - groupCores;
#if defined(DEEPEP_EP32_UDMA)
        if (h >= 1024U && rows >= 2048U) {
            for (uint32_t task = i; task < 8U || task == i; task += senders) Scatter(rows, task);
        } else
#endif
        if (rows) MteRows(rows, i, senders);
        FlushDirect();
        p_->Mark(prof::expert_last_read);
        Fence<HardEvent::MTE3_S>();
        p_->Mark(prof::push_end);
    }

    __aicore__ inline wire::Lane Source(uint32_t n)
    {
        if constexpr (h % 128U != 0U)
            if (n <= 32U) return {q_, (n + 7U - q_) / 8U, 1U, 0U, 8U};
        return wire::SourceLane(n, q_);
    }
    __aicore__ inline uint64_t Routes(uint32_t role) { return L::routes + (role * lanes + q_) * L::planStride; }
    __aicore__ inline uint64_t RouteFlag(uint32_t role) { return L::routeFlag + (role * lanes + q_) * 32U; }

    // Eight FP32 gates, four disjoint K masks and 24 bits of peer IDs.
    __aicore__ inline uint32_t RouteBytes(uint32_t n) { return ((n * 40U + 31U) & ~31U); }
    __aicore__ inline void PublishRoutes()
    {
        const auto lane = Source(bs_);
        const uint32_t n = lane.count;
        const uint32_t block = lane.step ? 1U : 8U;
        const uint32_t peer = rank_ ^ 16U;
        auto* local = args_->peerMems[rank_] + bank_;
        aclshmemx_submit_state_t batch{};
        for (uint32_t j = 0; j < n; j += block) {
            const uint32_t count = n - j < block ? n - j : block;
            const uint32_t t = lane.token(j);
            DataCopy(a_[j * 64U], UbxTransport::Tensor(ids_ + t * 64U), count * 64U);
            DataCopy(b_[j * 32U], UbxTransport::Tensor(weights_ + t * 32U), count * 32U);
        }
        if (n) {
            Fence<HardEvent::MTE2_V>();
            const uint32_t threads = n < 32U ? ((n + 3U) / 4U) * 32U : 256U;
            asc_vf_call<PlanRoutes<Experts / 32U>>(dim3(threads), reinterpret_cast<__ubuf__ int32_t*>(Ptr(a_)),
                reinterpret_cast<__ubuf__ uint32_t*>(Ptr(b_)), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(routes_)),
                n, rank_);
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(rank_, Routes(0)), routes_, RouteBytes(n) + (n > 8U ? 32U : 0U));
            // Build the first request during the local store. Publish fences
            // the body and the submit below waits for the local tag as well.
            aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + Routes(2)),
                local + Routes(0), Ptr(scratch_), RouteBytes(n), peer, q_, 7U, aclshmemx_defer_t(batch));
        }
        Publish(rank_, RouteFlag(0), bs_);
        p_->Mark(trace::routed);
        Fence<HardEvent::MTE3_S>();
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + RouteFlag(2));
        if (n) {
            aclshmemx_roce_qp_put_nbi(dst, local + RouteFlag(0), Ptr(scratch_), 32U, peer, q_, 7U,
                                      aclshmemx_submit_t(batch));
            issued_ = 320U;
        } else {
            UbxTransport::Put(args_, peer, dst, local + RouteFlag(0), 32U, scratch_);
            issued_ = 128U;
        }
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, RouteBytes(n) + 32U);
        p_->Add(prof::rdma_packets, n ? 2U : 1U);
        p_->Mark(prof::route_post);
        ForwardRoutes(1U, n);
    }
    __aicore__ inline void ForwardRoutes(uint32_t targetRole, uint32_t n)
    {
        if (n) DataCopy(Gm(rank_ ^ 8U, Routes(targetRole)), routes_, RouteBytes(n));
        Publish(rank_ ^ 8U, RouteFlag(targetRole), targetRole == 1U ? bs_ : activeBs_);
        p_->Add(prof::clos_bytes, RouteBytes(n) + 32U);
    }
    __aicore__ inline uint32_t ReadRoutes(uint32_t role, uint32_t length = UINT32_MAX,
                                        uint32_t first = 0U, uint32_t end = 64U)
    {
        activeBs_ = length == UINT32_MAX ? Observed(RouteFlag(role), prof::route_wait_ticks) : length;
        lane_ = Source(activeBs_);
        width_ = h / lane_.slices;
        const uint32_t n = lane_.count < end ? lane_.count : end;
        if (n > first) {
            DataCopy(routes_[first * 40U], Gm(rank_, Routes(role) + first * 40U), RouteBytes(n - first));
            Fence<HardEvent::MTE2_S>();
        }
        p_->First(prof::route_arrive);
        return n > first ? n - first : 0U;
    }
    __aicore__ inline uint32_t Mask(uint32_t row, uint32_t role)
    {
        return (routes_.template ReinterpretCast<uint32_t>().GetValue(row * 10U + 8U) >> (8U * role)) & 255U;
    }
    __aicore__ inline float Weight(uint32_t row, uint32_t k)
    {
        return routes_.template ReinterpretCast<float>().GetValue(row * 10U + k);
    }
    // One source half per reducer. Keep its eight peer masks outside all
    // four input pairs and outside the return queue scratch.
    uint32_t activeRole_ = UINT32_MAX;
    uint32_t loaded_ = 0U, encoded_ = 0U, wave_ = UINT32_MAX, halfReady_ = 0U, halfPacked_ = 0U;
    uint64_t directReady_ = 0U;
    uint32_t frames_ = 0U, prefixes_ = 0U;
    uint32_t completeRows_ = 0U;
    static constexpr uint32_t snapshotUb = rxMaps + 512U;
    // Put all four reads on MTE2 before the single handoff to SIMT.
    __aicore__ inline void ReadWindow(uint32_t j, uint32_t role, uint32_t count)
    {
        const uint32_t t = lane_.token(j);
        const uint64_t base = RxTag(0U, L::Group(role, t));
        const DataCopyParams peers{8U, 1U, uint16_t(L::groups * L::directoryBytes / 32U - 1U), 0U};
        DataCopy(ub_[snapshotUb], Gm(rank_, base + signalOffset), peers);
        DataCopy(ub_[snapshotUb + 256U], Gm(rank_, base + mapOffset + ((t >> 3U) & 7U) * 32U), peers);
        DataCopy(ub_[snapshotUb + 512U], Gm(rank_, L::memberFlag + L::Slot(role, t, 0U) * 32U), count * 256U);
        if (!(role & 1U))
            DataCopy(ub_[snapshotUb + 2560U], Gm(rank_, L::halfFlag + HalfKey(role, j) * 32U), count * 32U);
    }
    __aicore__ inline void StartWave(uint32_t j, uint32_t n, uint32_t role)
    {
        if (activeRole_ == role && wave_ == j / 8U) return;
        activeRole_ = role;
        wave_ = j / 8U;
        loaded_ = encoded_ = halfReady_ = halfPacked_ = completeRows_ = 0U;
        frames_ = prefixes_ = 0U;
        const uint32_t t = lane_.token(j), count = n - j < 8U ? n - j : 8U;
        auto snapshot = ub_[snapshotUb];
        auto result = snapshot.template ReinterpretCast<uint32_t>();
        auto* words = reinterpret_cast<__ubuf__ uint32_t*>(Ptr(snapshot));
        auto* slots = reinterpret_cast<__ubuf__ uint32_t*>(LocalRows().GetPhyAddr());
        const auto begin = p_->Clock();
        Fence<HardEvent::S_MTE2>();
        if (t < 32U || h < 1024U) {
            const uint32_t step = lane_.step ? lane_.step : 1U;
            DataCopy(snapshot, Gm(rank_, L::memberFlag + L::Slot(role, t, 0U) * 32U),
                     DataCopyParams{uint16_t(count), 8U, uint16_t(8U * (step - 1U)), 0U});
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<Snapshot>(dim3(64), words, slots, 8U * count, epoch_);
            Fence<HardEvent::V_S>();
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(256U);
        } else {
            ReadWindow(j, role, count);
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<DecodeWindow>(dim3(64), words,
                reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(routes_[j * 40U])), slots,
                reinterpret_cast<__ubuf__ uint32_t*>(HalfOffsets().GetPhyAddr()), count, role, rank_ & 7U, epoch_);
            Fence<HardEvent::V_S>();
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(352U);
            const uint32_t halves = result.GetValue(706U);
            halfReady_ = halves & 255U;
            halfPacked_ = result.GetValue(707U);
            completeRows_ = (result.GetValue(708U) | (result.GetValue(709U) << 4U)) & ~(halves >> 8U);
            if constexpr (Profile) {
                if (GetBlockIdx() < groupCores)
                    p_->Add(trace::windows, (uint64_t(__builtin_popcountll(directReady_)) << 32U) + 1U);
            }
        }
        p_->Elapsed(prof::member_poll_ticks, begin);
    }
    __aicore__ inline uint32_t Producer(uint32_t j, uint32_t k)
    {
        const uint32_t peers = routes_.template ReinterpretCast<uint32_t>().GetValue(j * 10U + 9U);
        return (peers >> (k * 3U)) & 7U;
    }
    __aicore__ inline LocalTensor<uint32_t> LocalRows()
    {
        return ub_[formatUb + 512U].template ReinterpretCast<uint32_t>();
    }
    __aicore__ inline bool Probe(uint64_t off, prof::Field ticks)
    {
        const uint64_t start = p_->Clock();
        Fence<HardEvent::S_MTE2>();
        DataCopy(status_.template ReinterpretCast<uint8_t>(), Gm(rank_, off), 32U);
        Fence<HardEvent::MTE2_S>();
        p_->Elapsed(ticks, start);
        return status_.GetValue(0) == epoch_ && status_.GetValue(1) == ~epoch_;
    }
    // Each reducer consumes eight consecutive tokens in a source wave.
    // A prefix and the final directory have distinct immutable records.
    __aicore__ inline bool ReadMap(uint32_t p, uint64_t tag, uint32_t word, bool prefix)
    {
        auto cache = ub_[rxMaps + p * 64U + (prefix ? 32U : 0U)];
        Fence<HardEvent::S_MTE2>();
        DataCopy(cache, Gm(rank_, tag + (prefix ? prefixOffset : 0U) + mapOffset + word * 32U), 32U);
        Fence<HardEvent::MTE2_S>();
        return cache.template ReinterpretCast<uint32_t>().GetValue(7) == epoch_;
    }
    static constexpr uint32_t flagScratch = formatUb + 1024U;
    __aicore__ inline bool FrameReady(uint64_t at, uint32_t i, uint32_t expected = 0U)
    {
        const uint64_t start = p_->Clock();
        auto marks = ub_[flagScratch];
        const uint16_t count = expected ? uint16_t(expected & 255U) : rawFrames;
        DataCopy(marks, Gm(rank_, at + 480U), DataCopyParams{count, 1U, 15U, 0U});
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<FrameMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(marks.GetPhyAddr()), epoch_);
        Fence<HardEvent::V_S>();
        const uint32_t n = marks.template ReinterpretCast<uint32_t>().GetValue(0);
        p_->Elapsed(prof::member_poll_ticks, start);
        if (!n || (expected && n != count)) return false;
        LocalRows().SetValue(i, expected ? expected : n);
        directReady_ |= 1ULL << i;
        return true;
    }
    __aicore__ inline bool SlotReady(uint32_t role, uint32_t j, uint32_t k)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k), bit = 1U << p, i = (j & 7U) * 8U + k;
        if (directReady_ & (1ULL << i)) return true;
        if (h < 1024U || p == (rank_ & 7U) || t < 32U) {
            if (!Probe(L::memberFlag + slot * 32U, prof::member_poll_ticks)) return false;
            LocalRows().SetValue(i, status_.GetValue(2));
            directReady_ |= 1ULL << i;
            return true;
        }
        const uint32_t group = L::Group(role, t), word = (t >> 3U) & 7U;
        const uint64_t tag = RxTag(p, group);
        const uint64_t framedAt = L::frames + uint64_t(slot) * L::frameStride;
        if (frames_ & bit) return FrameReady(framedAt, i);
        if (!(loaded_ & bit)) {
            if (Probe(tag + signalOffset, prof::member_poll_ticks)) {
                const uint32_t format = status_.GetValue(2);
                if (format && !(encoded_ & bit)) {
                    if (!ReadMap(p, tag, word, false)) return false;
                    encoded_ |= bit;
                }
                loaded_ |= bit;
            } else if (!(encoded_ & bit)) {
                if (group >= 3U && ReadMap(p, tag, word, false)) encoded_ |= bit;
                else if (!(prefixes_ & bit)) {
                    if (group >= 3U && ReadMap(p, tag, word, true)) prefixes_ |= bit;
                    else {
                        // A rank chooses one transport from its actual row
                        // count. Only a complete tagged row identifies MTE.
                        if (!FrameReady(framedAt, i)) return false;
                        frames_ |= bit;
                        return true;
                    }
                }
            }
        }
        const uint64_t mark = 1ULL << (slot & 63U);
        const bool prefix = !(encoded_ & bit);
        auto map = ub_[rxMaps + p * 64U + (prefix ? 32U : 0U)].template ReinterpretCast<uint64_t>();
        const uint64_t flags = ((encoded_ | prefixes_) & bit) ? map.GetValue(0) : 0ULL;
        uint32_t info = 0U;
        if (flags & mark) {
            const uint64_t low = map.GetValue(1), high = map.GetValue(2), prior = mark - 1ULL;
            const uint32_t offset = uint32_t(map.GetValue(3)) + WaveCodec::firstFrame * __builtin_popcountll(flags & prior) +
                __builtin_popcountll(low & prior) + 2U * __builtin_popcountll(high & prior);
            const uint32_t packed = WaveCodec::firstFrame + ((low & mark) != 0U) + 2U * ((high & mark) != 0U);
            info = (offset << 8U) | packed;
            if (!(loaded_ & bit)) {
                // The format record locates the row. Only matching generation
                // tags on every frame prove it has arrived before the final SO.
                if (!FrameReady(Rx(p, group) + uint64_t(offset) * 512U, i, info)) return false;
                p_->Add(GetBlockIdx() >= groupCores ? prof::half_sent0 : trace::prefix_used);
                return true;
            }
        } else if (!(loaded_ & bit)) return false;
        LocalRows().SetValue(i, info);
        directReady_ |= 1ULL << i;
        return true;
    }
    __aicore__ inline uint32_t Prefix(uint32_t role, uint32_t j, uint32_t mask)
    {
        const uint32_t cached = uint32_t(directReady_ >> ((j & 7U) * 8U));
        if (!(mask & ~cached)) return mask;
        uint32_t ready = 0U;
        for (; mask; mask &= mask - 1U) {
            const uint32_t k = __builtin_ctz(mask);
            if (!SlotReady(role, j, k)) break;
            ready |= 1U << k;
        }
        return ready;
    }
    __aicore__ inline bool HalfReady(uint32_t role, uint32_t j)
    {
        const uint32_t bit = 1U << (j & 7U);
        if (halfReady_ & bit) return true;
        if (!Probe(L::halfFlag + HalfKey(role, j) * 32U, prof::half_wait_ticks)) return false;
        halfReady_ |= bit;
        HalfOffsets().SetValue(j & 7U, status_.GetValue(3));
        halfPacked_ |= status_.GetValue(2) << (4U * (j & 7U));
        return true;
    }
    uint32_t heldRow_ = UINT32_MAX, heldMask_ = 0U;
    __aicore__ inline bool Saved(uint32_t role, uint32_t j)
    {
        return heldRow_ == (role * 64U + j);
    }
    __aicore__ inline bool Ready(uint32_t role, uint32_t j)
    {
        const uint32_t mask = Mask(j, role) & ~(Saved(role, j) ? heldMask_ : 0U);
        return Prefix(role, j, mask) == mask && (role != 2U || !Mask(j, 3U) || HalfReady(role, j));
    }
    // Probe once. A miss leaves the wave pending so a different role or
    // wave can use the core. One ordered FP32 prefix survives such switches.
    __aicore__ inline uint32_t TryPick(uint32_t role, uint32_t first, uint32_t pending)
    {
        uint32_t best = UINT32_MAX, take = 0U;
        for (; pending; pending &= pending - 1U) {
            const uint32_t j = first + uint32_t(__builtin_ctz(pending));
            const uint32_t mask = Mask(j, role) & ~(Saved(role, j) ? heldMask_ : 0U);
            const uint32_t prefix = Prefix(role, j, mask);
            if (prefix == mask && (role != 2U || !Mask(j, 3U) || HalfReady(role, j))) return j;
            if (prefix && !take && (!heldMask_ || Saved(role, j))) {
                best = j;
                take = prefix;
            }
        }
        if (take) {
            sum_ = ub_[81920U].template ReinterpretCast<float>();
            const bool fresh = !heldMask_;
            heldRow_ = role * 64U + best;
            heldMask_ |= take;
            ReduceHalf(role, best, take, fresh);
            if (GetBlockIdx() < groupCores) p_->Add(trace::incremental);
        }
        return UINT32_MAX;
    }
    __aicore__ inline uint32_t LoadMember(uint32_t role, uint32_t j, uint32_t k, LocalTensor<uint8_t> out)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k);
        uint32_t packed = 0U;
        if (h < 1024U || p == (rank_ & 7U) || t < 32U) {
            const uint32_t i = (j & 7U) * 8U + k;
            const uint32_t format = (directReady_ & (1ULL << i)) ? LocalRows().GetValue(i) :
                Observed(L::memberFlag + slot * 32U, prof::member_poll_ticks);
            const uint32_t offset = lane_.part * width_ * 2U;
            if (p == (rank_ & 7U)) {
                DataCopy(out, UbxTransport::Tensor(expert_ + uint64_t(format - firstLocal) * rawBytes + offset), width_ * 2U);
                p_->Add(prof::local_mte_bytes, width_ * 2U);
            } else {
                DataCopy(out, Payload(rank_, L::member + slot * L::raw + offset), width_ * 2U);
            }
        } else {
            const uint32_t i = (j & 7U) * 8U + k;
            while (!SlotReady(role, j, k)) {}
            const uint32_t info = LocalRows().GetValue(i);
            if (!info) {
                DataCopy(out, Payload(rank_, L::member + slot * L::raw), rawBytes);
            } else {
                const uint32_t n = info & 255U;
                const uint64_t at = (frames_ & (1U << p)) ? L::frames + uint64_t(slot) * L::frameStride :
                    Rx(p, L::Group(role, t)) + uint64_t(info >> 8U) * 512U;
                packed = n == rawFrames ? 0U : n;
                const bool overflow = n * 512U > L::raw;
                DataCopy(out, Payload(rank_, at), overflow ? L::raw : n * 512U);
                auto last = overflow ? ub_[flagScratch] : out[(n - 1U) * 512U];
                if (overflow) DataCopy(last, Payload(rank_, at + L::raw), 512U);
                Fence<HardEvent::MTE2_V>();
                asc_vf_call<UnstampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(out.GetPhyAddr()),
                                            reinterpret_cast<__ubuf__ const uint32_t*>(last.GetPhyAddr()), n);
                Fence<HardEvent::V_MTE2>();
                p_->Add(GetBlockIdx() >= groupCores ? prof::half_sent1 : trace::frame_rows);
            }
        }
        if constexpr (Profile) {
            const uint32_t core = GetBlockIdx();
            if (core >= groupCores) WaveEnd(prof::subtotal_post0, t / 64U);
            else if (role || core >= 3U * lanes) WaveEnd(prof::member_seen0, t / 64U);
        }
        p_->First(prof::member_ready_first);
        p_->Last(prof::member_ready_last);
        return packed;
    }
    template <bool First>
    __aicore__ inline void Pair(LocalTensor<uint8_t> x, LocalTensor<uint8_t> y, bool pa, bool pb, float wa, float wb)
    {
        if (pa && pb) WaveCodec::DecodeAddPair<true, true, First>(Ptr(x), Ptr(y), Accum(), wa, wb);
        else if (pa) WaveCodec::DecodeAddPair<true, false, First>(Ptr(x), Ptr(y), Accum(), wa, wb);
        else if (pb) WaveCodec::DecodeAddPair<false, true, First>(Ptr(x), Ptr(y), Accum(), wa, wb);
        else WaveCodec::DecodeAddPair<false, false, First>(Ptr(x), Ptr(y), Accum(), wa, wb);
    }
    __aicore__ inline void Fold(LocalTensor<uint8_t> x, bool first, bool packed, float weight)
    {
        if (width_ != h) {
            if (first) WaveCodec::FoldSlice<true, false>(Ptr(x), Accum(), weight, width_);
            else WaveCodec::FoldSlice<false, false>(Ptr(x), Accum(), weight, width_);
        } else if (first) WaveCodec::FoldRow<true, false>(Ptr(x), Accum(), weight, packed);
        else WaveCodec::FoldRow<false, false>(Ptr(x), Accum(), weight, packed);
    }
    // Fixed order within each half. Do not wait for an unrelated sender, or
    // for completion of the other 63 tokens in the same wave.
    __aicore__ inline void ReduceHalf(uint32_t role, uint32_t row, uint32_t mask, bool first = true)
    {
        if (!mask) return;
        if (width_ != h) {
            while (mask) {
                const uint32_t k = __builtin_ctz(mask);
                mask &= mask - 1U;
                LoadMember(role, row, k, a_);
                Fence<HardEvent::MTE2_V>();
                Fold(a_, first, false, Weight(row, k));
                Fence<HardEvent::V_MTE2>();
                first = false;
            }
            return;
        }
        // Four input pairs reuse the finished scan table. An incremental
        // reduction can retain its accumulator in the last pair slot.
        // MTE2 can load the next pair as V consumes the preceding one.
        uint32_t pair = 0U;
        while (mask) {
            // The fourth pair aliases a saved K prefix or a pending final
            // accumulator. Reuse pair zero only on that long reduction.
            const bool recycle = pair == 3U && (!activeRole_ || heldMask_ || !first);
            if (recycle) Fence<HardEvent::V_MTE2>();
            const uint32_t off = recycle ? 0U : (pair < 2U ? 0U : 65536U) + (pair & 1U) * (2U * L::raw);
            auto x = ub_[off];
            auto y = ub_[off + L::raw];
            const uint32_t ka = __builtin_ctz(mask);
            mask &= mask - 1U;
            const bool pa = LoadMember(role, row, ka, x);
            const float wa = Weight(row, ka);
            if (mask) {
                const uint32_t kb = __builtin_ctz(mask);
                mask &= mask - 1U;
                const bool pb = LoadMember(role, row, kb, y);
                const float wb = Weight(row, kb);
                Fence<HardEvent::MTE2_V>();
                if (first && pair == 0U) Pair<true>(x, y, pa, pb, wa, wb);
                else Pair<false>(x, y, pa, pb, wa, wb);
            } else {
                Fence<HardEvent::MTE2_V>();
                Fold(x, first && pair == 0U, pa, wa);
            }
            ++pair;
            if (mask) PipeBarrier<PIPE_V>();  // preserve the FP32 sum dependency
        }
        Fence<HardEvent::V_MTE2>();
    }
    __aicore__ inline void Resume(uint32_t role, uint32_t j, uint32_t mask)
    {
        const bool held = Saved(role, j);
        sum_ = ub_[held ? 81920U : 34816U].template ReinterpretCast<float>();
        ReduceHalf(role, j, mask & ~(held ? heldMask_ : 0U), !held);
        if (held) {
            heldMask_ = 0U;
            heldRow_ = UINT32_MAX;
        }
    }
    __aicore__ inline bool Single(uint32_t mask) { return mask && !(mask & (mask - 1U)); }
    __aicore__ inline uint32_t HalfKey(uint32_t role, uint32_t row)
    {
        return (role >> 1U) * L::rows + lane_.index(row);
    }
    // Exactly one BF16 rounding for a weighted half. The codec preserves
    // that BF16 bit pattern and falls back to the same raw row on overflow.
    __aicore__ inline uint32_t PackSum(bool compress, LocalTensor<uint8_t> raw, LocalTensor<uint8_t> packet,
                                      uint32_t next = UINT32_MAX)
    {
        PipeBarrier<PIPE_V>();
        Cast(raw.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
        uint32_t packed = 0U;
        if (compress) {
            PipeBarrier<PIPE_V>();
            packed = Encode(raw, packet, next);
        }
        Fence<HardEvent::V_MTE3>();
        return packed;
    }
    __aicore__ inline LocalTensor<uint32_t> HalfOffsets()
    {
        return ub_[formatUb + 896U].template ReinterpretCast<uint32_t>();
    }
    __aicore__ inline LocalTensor<uint8_t> RunRaw(uint32_t pos)
    {
        return !pos ? ub_[98304U] : pos == 1U ? ub_[55296U] : a_;
    }
    __aicore__ inline LocalTensor<uint8_t> RunPacket(uint32_t pos)
    {
        return pos < 2U ? ub_[98304U + L::raw + pos * 10240U] : packet_;
    }
    __aicore__ inline uint32_t StageHalf(uint32_t role, uint32_t j, uint32_t pos, uint32_t offset, bool queue)
    {
        const uint32_t mask = Mask(j, role);
        auto data = RunRaw(pos);
        uint32_t packed;
        if (Single(mask)) {
            packed = LoadMember(role, j, __builtin_ctz(mask), data);
            Fence<HardEvent::MTE2_MTE3>();
        } else {
            Resume(role, j, mask);
            packed = PackSum(h >= 1024U && activeBs_ > 32U, data, RunPacket(pos));
            if (packed) data = RunPacket(pos);
            if (GetBlockIdx() < groupCores) {
                p_->Add(packed ? trace::half_packed : trace::half_raw);
                p_->Add(trace::half_multi_bytes, packed ? packed * 512U : width_ * 2U);
            } else if constexpr (Profile) {
                const uint32_t bytes = packed ? packed * 512U : width_ * 2U;
                p_->Add(trace::relay_bytes, (uint64_t(bytes) << 32U) | (packed ? 1U : 65536U));
            }
        }
        const uint32_t bytes = packed ? packed * 512U : width_ * 2U;
        DataCopy(Gm(queue ? rank_ : rank_ ^ 8U, (queue ? L::halfTx : L::halfData) + offset), data, bytes);
        if (queue) {
            auto mark = tag_[pos * 8U];
            mark.SetValue(0, epoch_);
            mark.SetValue(1, ~epoch_);
            mark.SetValue(2, packed);
            mark.SetValue(3, offset);
        } else Publish(rank_ ^ 8U, L::halfFlag + HalfKey(role, j) * 32U, packed, offset);
        if constexpr (Profile) {
            if (GetBlockIdx() >= groupCores) p_->Add(prof::half_sent4, (uint64_t(bytes) << 32U) | 1U);
            else p_->Add(prof::partial_tokens);
        }
        p_->Add(prof::clos_bytes, bytes + 32U);
        return bytes;
    }
    // A lane has at most eight waves. Keep the work set in registers and
    // move to another wave only on a miss. Revisit the oldest after progress.
    struct Pending {
        uint64_t todo = 0, tried = 0, probed = 0;
        __aicore__ inline uint32_t Next()
        {
            if (!(todo & ~tried)) tried = 0;
            return uint32_t(__builtin_ctzll(todo & ~tried)) & ~7U;
        }
        __aicore__ inline uint32_t Rows(uint32_t first) const { return (todo >> first) & 255U; }
        __aicore__ inline void Miss(uint32_t first) { tried |= 255ULL << first; }
        __aicore__ inline void Finish(uint32_t first, uint32_t mask)
        {
            todo &= ~(uint64_t(mask) << first);
            tried = 0;
        }
    };
    // Two route sets coexist after scatter. Never use the local BS to index
    // either set, and do not share a wave's member/format cache across roles.
    static constexpr uint32_t halfRoutesUb = 51200U, hostRoutesUb = 126976U;
    static_assert(hostRoutesUb + L::planStride <= formatUb);
    struct RouteSet {
        uint32_t bs = 0;
        wire::Lane lane{};
        Pending work{};
    };
    __aicore__ inline uint64_t ActiveRows(uint32_t role, uint32_t n, uint32_t first = 0U)
    {
        const uint32_t wanted = role == 2U ? 0xffff0000U : (255U << (role * 8U));
        if (n <= 8U) {
            uint32_t bits = 0;
            auto words = routes_[first * 40U].template ReinterpretCast<uint32_t>();
            for (uint32_t i = 0; i < n; ++i)
                bits |= uint32_t((words.GetValue(i * 10U + 8U) & wanted) != 0U) << i;
            return bits;
        }
        auto out = ub_[snapshotUb].template ReinterpretCast<uint64_t>();
        Fence<HardEvent::S_V>();
        asc_vf_call<SelectRows>(dim3(64), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(routes_[first * 40U])),
            reinterpret_cast<__ubuf__ uint32_t*>(out.GetPhyAddr()), n, wanted);
        Fence<HardEvent::V_S>();
        return out.GetValue(0);
    }
    __aicore__ inline void SelectSet(const RouteSet& set, uint32_t region)
    {
        routes_ = ub_[region];
        lane_ = set.lane;
        activeBs_ = set.bs;
        width_ = h / lane_.slices;
    }
    __aicore__ inline uint32_t Choose(Pending& work, uint32_t role)
    {
        const uint32_t first = work.Next();
        StartWave(first, lane_.count, role);
        uint32_t pending = work.Rows(first);
        if (pending & completeRows_) return first + uint32_t(__builtin_ctz(pending & completeRows_));
        // Bound the time to the next ticket poll. Rotate misses within each
        // wave as well as across waves, including incomplete MTE senders.
        if (activeBs_ >= 256U) {
            uint32_t fresh = pending & ~uint32_t(work.probed >> first);
            if (!fresh) {
                work.probed &= ~(255ULL << first);
                fresh = pending;
            }
            pending = fresh & (0U - fresh);
            work.probed |= uint64_t(pending) << first;
        }
        const uint32_t j = TryPick(role, first, pending);
        if (j == UINT32_MAX) work.Miss(first);
        return j;
    }
    __aicore__ inline void SendHalf(uint32_t role, Pending& work, uint32_t j, bool& posted)
    {
        const uint32_t key = HalfKey(role, j), offset = key * L::raw, first = j & ~7U;
#if defined(DEEPEP_EP32_UDMA)
        // Only the two resident groups own QPs 8..23. Late helpers write
        // their disjoint half slots directly from UB without sharing an SQ.
        const bool queue = GetBlockNum() == 56U && GetBlockIdx() < groupCores && activeBs_ >= 256U;
        const uint32_t peer = rank_ ^ 8U;
#else
        constexpr bool queue = false;
#endif
        uint32_t r = j, bytes = 0U;
        do {
            bytes += StageHalf(role, r, r - j, offset + bytes, queue);
            ++r;
        } while (queue && posted && r - j < 3U && r < first + 8U &&
                 (work.Rows(first) & (1U << (r & 7U))) && Ready(role, r));
        work.Finish(first, ((1U << (r - j)) - 1U) << (j & 7U));
#if defined(DEEPEP_EP32_UDMA)
        if (queue) {
            const uint32_t marks = (r - j) * 32U;
            Fence<HardEvent::S_MTE3>();
            DataCopy(Gm(rank_, L::halfTxFlag + key * 32U), tag_.template ReinterpretCast<uint8_t>(), marks);
            aclshmemx_submit_state_t state{};
            uint32_t count = 0U;
            QueueData(peer, L::halfData + offset, args_->peerMems[rank_] + bank_ + L::halfTx + offset,
                      bytes, state, count);
            const uint64_t start = p_->Clock();
            Fence<HardEvent::MTE3_S>();
            p_->Elapsed(trace::stage_fence_ticks, start);
            Signal(peer, L::halfTxFlag + key * 32U, L::halfFlag + key * 32U, marks, state);
            p_->Add(prof::udma_rows, r - j);
            p_->Add(prof::udma_bytes, bytes + marks);
            if (r - j > 1U) p_->Add(prof::merged_returns);
            posted = true;
        }
#endif
        WaveEnd(prof::half_sent0, j / 8U);
    }
    __aicore__ inline uint32_t LoadHalf(uint32_t role, uint32_t j, LocalTensor<uint8_t> out)
    {
        while (!HalfReady(role, j)) {}
        const uint32_t packed = (halfPacked_ >> (4U * (j & 7U))) & 15U;
        const uint32_t offset = HalfOffsets().GetValue(j & 7U);
        if (role || GetBlockIdx() >= 3U * lanes) WaveEnd(prof::half_seen0, j / 8U);
        DataCopy(out, Payload(rank_, L::halfData + offset), packed ? packed * 512U : width_ * 2U);
        return packed;
    }
    __aicore__ inline void FoldSubtotal(bool first, bool packed)
    {
        if (width_ != h) {
            if (first) WaveCodec::FoldSlice<true, true>(Ptr(a_), Accum(), 1.0f, width_);
            else WaveCodec::FoldSlice<false, true>(Ptr(a_), Accum(), 1.0f, width_);
        } else if (first) WaveCodec::FoldRow<true, true>(Ptr(a_), Accum(), 1.0f, packed);
        else WaveCodec::FoldRow<false, true>(Ptr(a_), Accum(), 1.0f, packed);
    }
    __aicore__ inline void ReduceHost(uint32_t role, uint32_t j, uint32_t own, uint32_t other)
    {
        Resume(role, j, own);
        if (!other) return;
        const bool packed = LoadHalf(role, j, a_);
        Fence<HardEvent::MTE2_V>();
        if (Single(other)) Fold(a_, !own, packed, Weight(j, __builtin_ctz(other)));
        else FoldSubtotal(!own, packed);
        Fence<HardEvent::V_MTE2>();
    }
    uint32_t joinRow_ = UINT32_MAX;
    __aicore__ inline void FindReturn(uint32_t candidates)
    {
        // Never poll up to seven cold rows just to extend an already
        // sendable packet. A cached sibling needs no additional GM access.
        if (candidates & completeRows_) {
            joinRow_ = wave_ * 8U + uint32_t(__builtin_ctz(candidates & completeRows_));
            return;
        }
        if (activeBs_ >= 256U) candidates &= 0U - candidates;
        for (; candidates; candidates &= candidates - 1U) {
            const uint32_t j = wave_ * 8U + uint32_t(__builtin_ctz(candidates));
            if (Ready(2U, j)) {
                joinRow_ = j;
                break;
            }
        }
    }
    __aicore__ inline uint32_t StageReturn(uint32_t j, uint32_t pos, uint64_t dst, uint32_t& formats,
                                           uint32_t next)
    {
        const uint32_t own = Mask(j, 2U), other = Mask(j, 3U);
        uint32_t packed;
        // The first two return slots are disjoint from all four input
        // pairs, route cache and SQ scratch. The last may alias the input
        // arena because PostRun retires MTE3 before the next run starts.
        auto data = RunRaw(pos);
        auto packet = RunPacket(pos);
        if (!own || (!other && Single(own))) {
            // With no further contribution on this host, forward the existing
            // packet. Only a singleton still needs its gate at the source.
            packed = own ? LoadMember(2U, j, __builtin_ctz(own), data) : LoadHalf(2U, j, data);
            if (next != UINT32_MAX) FindReturn(next);
            Fence<HardEvent::MTE2_MTE3>();
        } else {
            ReduceHost(2U, j, own, other);
            const bool compress = h >= 1024U && activeBs_ > 64U;
            packed = PackSum(compress, data, packet, next);
            if (!compress && next != UINT32_MAX) FindReturn(next);
            if (packed) data = packet;
        }
        const uint32_t bytes = packed ? packed * 512U : width_ * 2U;
        // A run contains up to three ready rows in increasing slot order. Zero is absent,
        // 1 means raw. Larger values encode the number of complete frames.
        formats |= wire::RunField(j, packed);
        DataCopy(Payload(rank_, dst), data, bytes);
        if (GetBlockIdx() < lanes) p_->Add(packed ? prof::packed_returns : prof::raw_returns);
        else p_->Add(trace::feed_counts, packed ? 1U : 1ULL << 32U);
        return bytes;
    }
    // SHMEM reserves 64 + 128 * 2 bytes for a two-operation batch. Each
    // descriptor pair, source and tag stays private until this QP's Quiet.
    uint64_t lastPost_ = 0U, maxGap_ = 0U;
    template<bool Prepared>
    __aicore__ inline void PostRun(uint32_t off, uint32_t tag, uint32_t bytes, uint32_t formats, uint32_t rows)
    {
        const uint32_t peer = rank_ ^ 16U;
        auto* local = args_->peerMems[rank_] + bank_;
        auto* work = Ptr(scratch_[issued_]);
        issued_ += 320U;
        if constexpr (!Prepared) {
            auto marker = ub_[formatUb + 768U].template ReinterpretCast<uint32_t>();
            marker.SetValue(0, epoch_);
            marker.SetValue(1, ~epoch_);
            marker.SetValue(2, formats);
            marker.SetValue(3, ((off / (width_ * 2U)) << 16U) | bytes);
            Fence<HardEvent::S_MTE3>();
            DataCopy(Gm(rank_, L::txFlag + tag), ub_[formatUb + 768U], 32U);
        }
        aclshmemx_submit_state_t batch{};
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rx + off),
            local + L::tx + off, work, bytes, peer, q_, 7U, aclshmemx_defer_t(batch));
        // Only submit after the payload and its marker are visible in GM.
        // For a prepared run the producer already fenced both stores.
        if constexpr (!Prepared) Fence<HardEvent::MTE3_S>();
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rxFlag + tag),
            local + L::txFlag + tag, work, 32U, peer, q_, 7U, aclshmemx_submit_t(batch));
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes + 32U);
        p_->Add(prof::rdma_packets, 2U);
        if constexpr (Profile) {
            const uint64_t now = p_->Clock();
            if (lastPost_ && now - lastPost_ > maxGap_) maxGap_ = now - lastPost_;
            lastPost_ = now;
            p_->Set(prof::half_sent6, maxGap_);
            p_->Add(trace::returns_bytes, bytes);
            p_->Add(rows == 1U ? prof::total_rows : rows == 2U ? prof::members_pushed : prof::tokens);
            if (rows > 1U) {
                p_->Add(prof::merged_returns);
                const uint32_t slots = wire::RunMask(formats);
                if (slots != (((1U << rows) - 1U) << __builtin_ctz(slots)))
                    p_->Add(prof::direct_rows_sent);  // Non-adjacent runs on the eight QP owners.
            }
            p_->First(prof::partial_send_first);
            p_->Last(prof::partial_send_last);
        }
    }
    // Scheduling is local to the card. The paired route controls the job
    // count, including when the sender and the source have different BS.
    __aicore__ inline bool SplitReturns() { return GetBlockNum() == 56U && bs_ >= 256U; }

    // A wave has one producer. Compact ready rows within its eight reserved
    // slots. The run head remains at the first logical row even after a skip.
    template<bool Feed>
    __aicore__ inline void ProduceRun(Pending& work, uint64_t original, uint32_t j, uint32_t limit)
    {
        const uint32_t first = j & ~7U;
        const uint32_t cursor = first + __builtin_popcount(uint32_t((original ^ work.todo) >> first) & 255U);
        const uint32_t head = lane_.ReturnSlot(cursor);
        const uint32_t off = head * width_ * 2U, tag = lane_.ReturnSlot(j) * 32U;
        uint32_t formats = 0U, bytes = 0U, r = j, rows = 0U;
        do {
            const uint32_t bit = 1U << (r & 7U);
            work.Finish(first, bit);
            const uint32_t candidates = rows + 1U < limit ? work.Rows(first) & ~(bit - 1U) : 0U;
            joinRow_ = UINT32_MAX;
            bytes += StageReturn(r, rows++, L::tx + off + bytes, formats, candidates ? candidates : UINT32_MAX);
            r = joinRow_;
        } while (r != UINT32_MAX);
        if constexpr (Feed) {
            // The ticket itself is the immutable RDMA notification source.
            Publish(rank_, L::txFlag + tag, formats, (head << 16U) | bytes, 3U);
            p_->First(trace::feed_begin);
            p_->Last(trace::feed_end);
        } else {
            PostRun<false>(off, tag, bytes, formats, rows);
            WaveEnd(prof::subtotal_post0, first / 8U);
        }
    }

    // The next ticket can travel on MTE2 during the owner's local reduction.
    // Do not alias the frame-probe scratch or the active window.
    static constexpr uint32_t ticketUb = snapshotUb + 2848U;
    static_assert(ticketUb + 256U <= 160U * 1024U);
    __aicore__ inline void RequestTickets(uint32_t first)
    {
        const uint32_t count = lane_.count - first < 8U ? lane_.count - first : 8U;
        Fence<HardEvent::S_MTE2>();
        DataCopy(ub_[ticketUb], Gm(rank_, L::txFlag + lane_.ReturnSlot(first) * 32U), count * 32U);
        SetFlag<HardEvent::MTE2_S>(4U);
    }
    __aicore__ inline void Pump(Pending& tickets, uint32_t first)
    {
        uint32_t outstanding = tickets.Rows(first);
        const uint32_t start = lane_.ReturnSlot(first);
        auto records = ub_[ticketUb].template ReinterpretCast<uint32_t>();
        const uint64_t before = p_->Clock();
        WaitFlag<HardEvent::MTE2_S>(4U);
        p_->Elapsed(prof::half_sent7, before);
        p_->Add(trace::qp_probe);
        const uint32_t previous = outstanding;
        for (uint32_t scan = outstanding; scan; scan &= scan - 1U) {
            const uint32_t i = __builtin_ctz(scan);
            if (records.GetValue(8U * i) != epoch_ || records.GetValue(8U * i + 1U) != ~epoch_) continue;
            const uint32_t formats = records.GetValue(8U * i + 2U);
            const uint32_t descriptor = records.GetValue(8U * i + 3U);
            const uint32_t mask = wire::RunMask(formats);
            outstanding &= ~mask;
            scan &= ~(mask & ~(1U << i));
            PostRun<true>((descriptor >> 16U) * width_ * 2U, (start + i) * 32U,
                          descriptor & 65535U, formats, __builtin_popcount(mask));
            WaveEnd(prof::subtotal_post0, first / 8U);
        }
        if (outstanding == previous) {
            tickets.Miss(first);
            return;
        }
        p_->Add(trace::qp_ready);
        p_->Add(trace::qp_feed, __builtin_popcount(previous ^ outstanding));
        tickets.Finish(first, previous ^ outstanding);
    }
    __aicore__ inline void CrossHost()
    {
        PublishRoutes();
        const uint32_t n = ReadRoutes(2U);
        ForwardRoutes(3U, n);
        p_->Mark(prof::partial_begin);
        const uint64_t active = ActiveRows(2U, n);
        Pending tickets{SplitReturns() ? active & wire::assisted : 0ULL};
        Pending work{active ^ tickets.todo};
        uint32_t limit = 1U;
        while (work.todo || tickets.todo) {
            // Start the link with the first available row. Then interleave
            // at most one local run with one ready-ticket snapshot.
            const uint64_t before = work.todo | tickets.todo;
            const uint32_t j = work.todo ? Choose(work, 2U) : UINT32_MAX;
            const uint32_t first = tickets.todo ? tickets.Next() : UINT32_MAX;
            if (tickets.todo) RequestTickets(first);
            if (j != UINT32_MAX) ProduceRun<false>(work, active, j, limit);
            if (tickets.todo) Pump(tickets, first);
            if (before != (work.todo | tickets.todo)) {
                if constexpr (Profile) {
                    const uint64_t remaining = work.todo | tickets.todo;
                    if (remaining && __builtin_ctzll(remaining) / 8U < (63U - __builtin_clzll(before ^ remaining)) / 8U)
                        p_->Add(trace::qp_skip);
                }
                limit = 3U;
            }
        }
        p_->Mark(prof::partial_end);
        p_->Mark(prof::quiet_begin);
        UbxTransport::Quiet(rank_ ^ 16U, scratch_[issued_]);
        p_->Mark(prof::quiet_end);
    }

    // Load the route set that arrived first. In particular, local subtotal
    // work can begin while the other host is still sending its gate vector.
    __aicore__ inline bool OpenSet(RouteSet& set, uint32_t role, uint64_t assigned, bool blocking)
    {
        uint32_t length = UINT32_MAX;
        if (!blocking) {
            if (!Probe(RouteFlag(role), prof::route_wait_ticks)) return false;
            length = status_.GetValue(2);
        }
        routes_ = ub_[role == 2U ? hostRoutesUb : halfRoutesUb];
        // Assignments are contiguous whole waves. Load only the useful
        // part of each route set into its original lane-relative offsets.
        const uint32_t first = __builtin_ctzll(assigned), end = 64U - __builtin_clzll(assigned);
        const uint32_t count = ReadRoutes(role, length, first, end);
        set.bs = activeBs_;
        set.lane = lane_;
        set.work.todo = ActiveRows(role, count, first) << first;
        return true;
    }
    // Final reducers have no incoming subtotal during startup. Prepare one
    // early remote wave without sharing its SQ or writing any other wave.
    __aicore__ inline void FeedEarly()
    {
        p_->Mark(prof::partial_begin);
        RouteSet host;
        OpenSet(host, 2U, wire::FeedWaves(3U), true);
        const uint64_t active = host.work.todo;
        while (host.work.todo) {
            const uint32_t j = Choose(host.work, 2U);
            if (j != UINT32_MAX) ProduceRun<true>(host.work, active, j, 3U);
        }
        p_->Mark(prof::partial_end);
    }
    __aicore__ inline void Cooperate(uint32_t role, bool late)
    {
        const bool split = SplitReturns();
        const uint64_t halves = !split ? ~0ULL : late ? wire::lateHalves : ~wire::lateHalves;
        const uint64_t owner = split ? wire::FeedWaves(GetBlockIdx() / lanes) : 0ULL;
        RouteSet relay, host;
        bool haveRelay = false, haveHost = !split, posted = false;
        uint64_t original = 0;
        uint32_t last = 0U;
        if (!late) p_->Mark(prof::partial_begin);
        // Keep UDMA scratch clear of the second output slot on the UB.
        scratch_ = ub_[tableUb];
        do {
            if (!haveRelay) haveRelay = OpenSet(relay, role, halves, haveHost && !host.work.todo);
            if (!haveHost) {
                haveHost = OpenSet(host, 2U, owner, haveRelay && !relay.work.todo);
                original = host.work.todo;
            }
            // Prefer an eligible cross-host result. Alternate with its relay
            // counterpart; a miss never blocks work on the other dependency.
            const bool preferHost = role == 1U || last == role;
            bool missed = false;
            for (uint32_t attempt = 0; attempt < 2U; ++attempt) {
                const bool feed = preferHost != (attempt != 0U);
                auto& set = feed ? host : relay;
                if (!set.work.todo) continue;
                const uint32_t task = feed ? 2U : role;
                SelectSet(set, feed ? hostRoutesUb : halfRoutesUb);
                const uint32_t j = Choose(set.work, task);
                if (j == UINT32_MAX) {
                    missed = true;
                    continue;
                }
                if constexpr (Profile) {
                    if (last && last != task) p_->Add(trace::exchanges);
                    if (missed || (j >> 3U) > uint32_t(__builtin_ctzll(set.work.todo)) / 8U)
                        p_->Add(trace::bypass);
                }
                if (feed) ProduceRun<true>(set.work, original, j, 3U);
                else SendHalf(role, set.work, j, posted);
                last = task;
                break;
            }
        } while (!haveRelay || !haveHost || relay.work.todo || host.work.todo);
#if defined(DEEPEP_EP32_UDMA)
        if (posted) {
            p_->First(prof::direct_ready_first);
            const uint64_t start = p_->Clock();
            aclshmemx_udma_qp_quiet(rank_ ^ 8U, Queue());
            p_->Elapsed(prof::udma_quiet_ticks, start);
            p_->Add(prof::udma_quiets);
            p_->Last(prof::direct_ready_last);
        }
#endif
        Fence<HardEvent::MTE3_S>();
        if (!late) p_->Mark(prof::partial_end);
    }

    // The head identifies up to three rows in the same wave. Only read
    // actual headers, never wait on an interior row. Its offset is the sum
    // of the preceding lengths in that run, not a fixed slot stride.
    struct Returns {
        uint32_t formats = 0U;
        uint32_t offset[8];
    };
    __aicore__ inline void ObserveRuns(Returns& runs, uint32_t first, uint32_t count)
    {
        const uint64_t start = p_->Clock();
        auto record = ub_[flagScratch].template ReinterpretCast<uint32_t>();
        Fence<HardEvent::S_MTE2>();
        DataCopy(ub_[flagScratch], Gm(rank_, L::rxFlag + lane_.ReturnSlot(first) * 32U), count * 32U);
        Fence<HardEvent::MTE2_S>();
        for (uint32_t i = 0; i < count; ++i) {
            if (wire::RunFormat(runs.formats, i)) continue;
            if (record.GetValue(i * 8U) != epoch_ || record.GetValue(i * 8U + 1U) != ~epoch_) continue;
            const uint32_t formats = record.GetValue(i * 8U + 2U);
            uint32_t cursor = (record.GetValue(i * 8U + 3U) >> 16U) * width_ * 2U;
            runs.formats |= formats;
            for (uint32_t j = i; j < count; ++j) {
                const uint32_t f = wire::RunFormat(formats, j);
                if (!f) continue;
                runs.offset[j] = cursor;
                cursor += wire::RowBytes(f, width_);
            }
            WaveEnd(prof::subtotal_seen0, first / 8U);
            p_->First(prof::remote_ready_first);
            p_->Last(prof::remote_ready_last);
        }
        p_->Elapsed(prof::final_poll_ticks, start);
    }
    struct Work {
        uint32_t j, remaining, other;
    };
    // Prefer a ready run head or a cached first K slot. Unassigned tokens
    // hold one bit each and own neither an accumulator nor a data buffer.
    __aicore__ inline uint32_t NextWork(uint32_t first, uint32_t& waiting, const Returns& runs)
    {
        uint32_t pick = __builtin_ctz(waiting);
        for (uint32_t todo = waiting; todo; todo &= todo - 1U) {
            const uint32_t i = __builtin_ctz(todo), j = first + i, mask = Mask(j, 0U);
            if (mask) {
                const uint32_t k = __builtin_ctz(mask);
                if (!(directReady_ & (1ULL << (i * 8U + k))) &&
                    !(loaded_ & (1U << Producer(j, k)))) continue;
            }
            if (!mask && !Mask(j, 1U) && (Mask(j, 2U) | Mask(j, 3U)) && !wire::RunFormat(runs.formats, i)) continue;
            pick = i;
            break;
        }
        waiting &= ~(1U << pick);
        return first + pick;
    }
    __aicore__ inline void Start(Work& row, uint32_t j)
    {
        row.j = j;
        row.remaining = Mask(j, 0U);
        row.other = Mask(j, 1U);
    }
    __aicore__ inline float Contribution(uint32_t j, uint32_t mask)
    {
        return Single(mask) ? Weight(j, __builtin_ctz(mask)) : 1.0f;
    }
    __aicore__ inline bool Advance(Work& row, uint32_t slot, const Returns& runs, uint32_t busy,
                                   LocalTensor<uint8_t> result)
    {
        const uint32_t j = row.j, i = j & 7U;
        const uint32_t own = Mask(j, 0U), other = Mask(j, 1U), remote = Mask(j, 2U) | Mask(j, 3U);
        const uint32_t format = wire::RunFormat(runs.formats, i);
        // After SQ retirement, reuse both the prefix and descriptor arenas.
        const uint32_t acc = slot < 2U ? (slot ? 98304U : 34816U) : (slot == 2U ? 81920U : tableUb);
        sum_ = ub_[acc].template ReinterpretCast<float>();
        if (row.remaining) {
            const uint32_t ready = Prefix(0U, j, row.remaining);
            if (!ready) return false;
            p_->First(trace::local_early);
            if (slot) p_->First(trace::second_slot);
            ReduceHalf(0U, j, ready, row.remaining == own);
            row.remaining ^= ready;
            if (remote && !format) {
                const uint32_t core = GetBlockIdx();
                const uint32_t shift = core >= lanes && core < 3U * lanes ? 16U : 0U;
                p_->Add(trace::advance, uint64_t(__builtin_popcount(ready)) << shift);
            }
            if (row.remaining) return false;
        }
        if (row.other && !HalfReady(0U, j)) return false;
        // A ready half can be folded while the other host is still in flight.
        // When both are ready the two folds share a single FP32 accumulator read.
        const bool pair = width_ == h && own && row.other && remote && format;
        const bool lastHalf = width_ == h && row.other && !remote;
        bool halfPacked = false;
        if (row.other) {
            halfPacked = LoadHalf(0U, j, pair ? b_ : a_);
            if (!pair && !lastHalf) {
                Fence<HardEvent::MTE2_V>();
                if (Single(other)) Fold(a_, !own, halfPacked, Weight(j, __builtin_ctz(other)));
                else FoldSubtotal(!own, halfPacked);
                Fence<HardEvent::V_MTE2>();
                row.other = 0U;
            }
        }
        if (remote) {
            if (!format) return false;
            DataCopy(a_, Payload(rank_, L::rx + runs.offset[i]), wire::RowBytes(format, width_));
        }
        if (remote || lastHalf) Fence<HardEvent::MTE2_V>();
        if (busy & (1U << (slot & 1U))) WaitFlag<HardEvent::MTE3_V>(slot & 1U);
        auto* out = reinterpret_cast<__ubuf__ uint16_t*>(Ptr(result));
        if (pair) {
            const float wa = Contribution(j, other), wb = Contribution(j, remote);
            if (halfPacked && format != 1U) WaveCodec::FinishPair<true, true>(Ptr(b_), Ptr(a_), Accum(), wa, wb, out);
            else if (halfPacked) WaveCodec::FinishPair<true, false>(Ptr(b_), Ptr(a_), Accum(), wa, wb, out);
            else if (format != 1U) WaveCodec::FinishPair<false, true>(Ptr(b_), Ptr(a_), Accum(), wa, wb, out);
            else WaveCodec::FinishPair<false, false>(Ptr(b_), Ptr(a_), Accum(), wa, wb, out);
        } else if (lastHalf || (width_ == h && remote)) {
            const bool packed = lastHalf ? halfPacked : format != 1U;
            const float w = Contribution(j, lastHalf ? other : remote);
            if (own || (!lastHalf && other)) WaveCodec::FinishRow<false>(Ptr(a_), Accum(), w, packed, out);
            else WaveCodec::FinishRow<true>(Ptr(a_), Accum(), w, packed, out);
        } else {
            if (remote) Fold(a_, !(own | other), false, Contribution(j, remote));
            else if (!(own | other)) Duplicate(sum_, 0.0f, width_);
            PipeBarrier<PIPE_V>();
            Cast(result.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
        }
        if (remote || lastHalf) Fence<HardEvent::V_MTE2>();
        return true;
    }
    struct OutputTile {
        uint32_t first, count, waiting, live;
        Work work[2];
        Returns runs;
        bool refresh;
    };

    __aicore__ inline void BeginTile(OutputTile& t, uint32_t first, uint32_t n, uint32_t mask)
    {
        StartWave(first, n, 0U);
        t.first = first;
        t.count = n - first < 8U ? n - first : 8U;
        t.waiting = ((1U << t.count) - 1U) & mask;
        t.runs.formats = 0U;
        t.refresh = false;
        const uint32_t depth = Single(t.waiting) ? 1U : 2U;
        t.live = (1U << depth) - 1U;
        for (uint32_t s = 0; s < depth; ++s) {
            const uint32_t j = NextWork(first, t.waiting, t.runs);
            Start(t.work[s], j);
            t.refresh |= (Mask(j, 2U) | Mask(j, 3U)) != 0U;
        }
    }
    __aicore__ inline bool Progress(OutputTile& t, uint32_t window, uint32_t& busy, bool ahead)
    {
        if (t.refresh) ObserveRuns(t.runs, t.first, t.count);
        bool progress = false;
        t.refresh = false;
        for (uint32_t todo = t.live; todo; todo &= todo - 1U) {
            const uint32_t s = __builtin_ctz(todo), j = t.work[s].j;
            auto& row = t.work[s];
            const uint32_t waiting = row.remaining | row.other;
            auto result = ub_[s ? 114688U : 55296U];
            if (!Advance(row, 2U * window + s, t.runs, busy, result)) {
                progress |= waiting != (row.remaining | row.other);
                t.refresh |= !wire::RunFormat(t.runs.formats, j) && (Mask(j, 2U) | Mask(j, 3U));
                continue;
            }
            Fence<HardEvent::V_MTE3>();
            DataCopy(UbxTransport::Tensor(output_ + lane_.index(j) * width_ * 2U), result, width_ * 2U);
            SetFlag<HardEvent::MTE3_V>(s);
            busy |= 1U << s;
            WaveEnd(prof::final_end0, t.first / 8U);
            p_->First(prof::final_first_token);
            p_->Last(prof::final_last_token);
            p_->Add(prof::final_tokens);
            if constexpr (Profile) if (ahead) p_->Add(trace::advance, 1ULL << 32U);
            progress = true;
            if (!t.waiting) t.live &= ~(1U << s);
            else {
                const uint32_t next = NextWork(t.first, t.waiting, t.runs);
                Start(row, next);
                t.refresh |= !wire::RunFormat(t.runs.formats, next) && (Mask(next, 2U) | Mask(next, 3U));
            }
        }
        return progress;
    }
    __aicore__ inline void Final(uint32_t worker)
    {
        if (worker && bs_ <= 64U) return;
        routes_ = ub_[halfRoutesUb];
        const uint32_t n = ReadRoutes(0U);
        if (!n || (worker && n <= 8U)) return;
        auto* ticket = reinterpret_cast<__gm__ uint32_t*>(args_->peerMems[rank_] + bank_ +
                                                         Routes(0) + RouteBytes(n));
        p_->Mark(prof::source_begin);
        // Keep two independent pairs of ordered FP32 sums in UB. Only claim
        // a second tile on a stall. No partial sum is spilled or moved.
        OutputTile tiles[2];
        uint32_t busy = 0U, live = 0U, w = 0U;
        bool exhausted = n <= 8U;
        if (!worker) {
            BeginTile(tiles[0], 0U, n, 255U);
            live = 1U;
        }
        while (live || !exhausted) {
            auto& tile = tiles[w];
            if (!(live & (1U << w))) {
                const uint32_t job = 2U + __asc_aicore::asc_atomic_add(ticket, 1U);
                if (job * 4U >= n) {
                    exhausted = true;
                    w ^= 1U;
                    continue;
                }
                BeginTile(tile, (job / 2U) * 8U, n, (job & 1U) ? 240U : 15U);
                live |= 1U << w;
            } else StartWave(tile.first, n, 0U);
            const bool ahead = Profile && live == 3U && tiles[w ^ 1U].first < tile.first;
            const bool progress = Progress(tile, w, busy, ahead);
            if (!tile.live) {
                live &= ~(1U << w);
                if (live) w ^= 1U;
            } else if (!progress && (!exhausted || live == 3U)) w ^= 1U;
        }
        for (; busy; busy &= busy - 1U) WaitFlag<HardEvent::MTE3_V>(uint32_t(__builtin_ctz(busy)));
        p_->Mark(prof::output_done);
    }

public:
    __aicore__ inline void Run(const __gm__ UbxTransport::Args* args, GM_ADDR expert, GM_ADDR triples,
                              GM_ADDR counts, GM_ADDR weights, GM_ADDR ids, GM_ADDR output,
                              uint32_t bs, uint32_t limit, uint32_t magic, StageProfile<Profile>* profile)
    {
        args_ = args; p_ = profile; rank_ = args->rank; epoch_ = magic; bs_ = bs;
        expert_ = expert; triples_ = triples; counts_ = counts;
        weights_ = weights; ids_ = ids; output_ = output;
        bank_ = UbxDispatch::DispatchServerDedupWindowOffset(magic);
        TPipe pipe;
        TBuf<> arena;
        pipe.InitBuffer(arena, 160U * 1024U);
        ub_ = arena.Get<uint8_t>();
        a_ = ub_; b_ = ub_[16384U]; packet_ = ub_[24576U];
        sum_ = ub_[34816U].template ReinterpretCast<float>();
        routes_ = ub_[51200U]; scratch_ = ub_[55296U];
        tag_ = ub_[64512U].template ReinterpretCast<uint32_t>();
        status_ = ub_[65024U].template ReinterpretCast<uint32_t>();
        const uint32_t core = GetBlockIdx();
        q_ = core % lanes;
        p_->Set(prof::role, core < groupCores ? core / lanes : 4U);
        p_->Mark(prof::init_done);
        if (core < lanes) {
            // Up to 64 singleton runs, one ready per run, route + route ready,
            // and a final Quiet. These cores never need the scatter table.
            scratch_ = ub_[tableUb];
            CrossHost();
        } else if (core < 3U * lanes) {
            Cooperate(core < 2U * lanes ? 3U : 1U, false);
        } else if (core < groupCores) {
            if (SplitReturns()) FeedEarly();
        } else {
            SendRows(limit);
            if (core >= 5U * lanes && SplitReturns()) Cooperate(core < 6U * lanes ? 3U : 1U, true);
        }
        // All workers can steal complete four-token tiles after their own
        // communication has retired. Only the resident group owns wave zero.
        Final(core >= 3U * lanes && core < groupCores ? 0U : 1U);
    }
};
}  // namespace UbxCombine::Ep32
