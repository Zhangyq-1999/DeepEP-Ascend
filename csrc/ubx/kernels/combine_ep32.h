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
inline constexpr auto host_inputs = prof::expert_read_bytes;
inline constexpr auto advance = prof::partial_tokens, local_early = prof::partial_first_token;
inline constexpr auto half_multi_bytes = prof::member_polls, half_bytes = prof::tokens;
inline constexpr auto shared_bytes = prof::partial_begin, index_end = prof::partial_end;
inline constexpr auto first_assist = prof::partial_send_first;
inline constexpr auto packed_frames = prof::half_sent2, map_bytes = prof::half_sent3;
inline constexpr auto returns_bytes = prof::push_begin, post_gap = prof::drain_end;
inline constexpr auto routed = prof::push_end;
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
// Only scatter workers use the packed relay byte counters. QP owners
// have separate fields for run lengths and the last local half read.
inline constexpr auto return_runs = prof::direct_rows_sent, relay_bytes = prof::cross_host_rdma_bytes;
inline constexpr auto relay_total = prof::route_post, final_half = prof::expert_first_read;
inline constexpr auto windows = prof::same_host_peer_mte_bytes;
inline constexpr auto remote_last = prof::half_sent4, local_first = prof::half_sent5;
// Queue owners 32..39 never produce half subtotals. Count helper
// results actually selected on the remote path, not just encoded rows.
inline constexpr auto remote_candidates = prof::half_sent0, remote_packed = prof::half_sent1;
inline constexpr auto remote_late = prof::half_sent6;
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
        __ubuf__ uint32_t* index, __ubuf__ uint32_t* bits, uint32_t n, uint32_t buckets)
{
    for (uint32_t i = threadIdx.x; i < n; i += 256U) {
        const uint32_t key = jobs[i], slot = key >> 17U;
        if (buckets != UINT32_MAX && (slot < 4U * 512U || !(buckets & (1U << (slot >> 9U))))) continue;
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
        uint32_t begin, uint32_t end, uint32_t role, uint32_t self, uint32_t epoch)
{
    const uint32_t i = threadIdx.x, row = i >> 3U, k = i & 7U;
    const bool active = row >= begin && row < end && (routes[row * 10U + 8U] & (1U << (role * 8U + k)));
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

    const bool owner = !(role & 1U) && i >= begin && i < end;
    uint32_t packed = 0U;
    bool found = false;
    if (owner) {
        const auto* half = records + 640U + i * 8U;
        found = half[0] == epoch && half[1] == ~epoch;
        if (found) {
            offsets[i] = half[3];
            packed = half[2] << (4U * i);
        }
    }
    // Sender mode is uniform within this launch. Remembering a peer
    // avoids probing the MTE fallback on every still-in-flight SO.
    const uint32_t udma = asc_ballot(i < 8U && (i == self ||
        (records[8U * i] == epoch && records[8U * i + 1U] == ~epoch)));
    const uint32_t halves = asc_ballot(found);
    const uint32_t blocked = asc_ballot(role == 2U && owner && !found && (routes[10U * i + 8U] >> 24U));
    #pragma unroll
    for (uint32_t d = 1U; d < 8U; d <<= 1U)
        packed |= asc_shfl(packed, int32_t((i & 31U) ^ d), 32);
    if (!i) {
        records[706] = halves | (blocked << 8U) | (udma << 16U);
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
// One warp per active slot. Build the directory for both formats,
// displacing payload bytes only for independently consumable frames.
__simt_vf__ __launch_bounds__(64) inline void DescribeBatch(__ubuf__ uint32_t* first, __ubuf__ uint32_t* second,
        __ubuf__ uint32_t* sizes, __ubuf__ uint32_t* flags, uint32_t keys, uint32_t rows, uint32_t epoch, bool ordered)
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
    if (!ordered) {
        auto* row = slot ? second : first;
        auto* tag = row + lane * 128U + 126U;
        if (lane + 1U < n) {
            auto* dst = row + n * 126U + lane * 2U;
            dst[0] = tag[0];
            dst[1] = tag[1];
        }
        tag[0] = epoch;
        tag[1] = ~epoch ^ n;
    }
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
// Each active route contributes seventeen possible eight-byte frame
// tags. Check a complete generation, leaving the next DMA bank disjoint.
__simt_vf__ __launch_bounds__(256) inline void CheckSlotFlags(__ubuf__ uint32_t* tags,
                                                              uint32_t active, uint32_t epoch)
{
    const uint32_t lane = threadIdx.x & 31U, slot = threadIdx.x >> 5U;
    const bool live = active & (1U << slot);
    auto* row = tags + slot * 40U;
    const uint32_t ticket = live ? row[1] : 0U;
    const uint32_t frames = ticket ^ ~epoch;
    const bool legal = live && ((frames >= 12U && frames <= 15U) || frames == 17U);
    const uint32_t missing = asc_ballot(legal && lane < frames &&
        (row[2U * lane] != epoch || row[2U * lane + 1U] != ticket));
    if (!lane) tags[320U + slot] = legal && !missing ? frames : 0U;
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
#if defined(DEEPEP_EP32_UDMA)
    uint32_t drainPeer_ = UINT32_MAX;
#endif
    uint64_t bank_;
    wire::Lane lane_{};
    uint32_t width_ = h, activeBs_ = 0U;
    GM_ADDR expert_;
    GM_ADDR output_;
    GM_ADDR weights_;
    GM_ADDR ids_;
    GM_ADDR folds_;
    uint32_t capacity_, lengths_[4] = {};
    bool planned_ = false, domainRows_ = false;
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
        // A short member can go straight into a framed return without
        // re-encoding. Reserve room for the displaced generation words.
        if (h == 4096U && DirectTeam()) {
            const uint32_t frames = WaveCodec::FrameLength(WaveCodec::body + misses);
            return frames == rawFrames ? 0U : frames;
        }
        const uint32_t frames = (WaveCodec::body + misses + 511U) >> 9U;
        return frames > 1U && frames * 512U < rawBytes ? frames : 0U;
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
        if (domainRows_) {
            WaveCodec::Encode<true, true>(Ptr(raw), Ptr(Packet(s)),
                reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr()), epoch_);
            SetFlag<HardEvent::V_MTE3>(s + 1U);
        } else WaveCodec::Encode<!Dense>(Ptr(raw), Ptr(Packet(s)), reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr()));
        if constexpr (!Dense) SetFlag<HardEvent::V_S>(s + 1U);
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
    uint32_t directPeer_ = UINT32_MAX, directKey_ = 0U, directSlot_ = 0U, directFrames_ = 0U;
    __aicore__ inline void FlushDirect()
    {
        if (directPeer_ == UINT32_MAX) return;
        WaitFlag<HardEvent::MTE3_S>(4U);
        auto record = tag_[8U + 8U * directSlot_];
        record.SetValue(0, epoch_);
        record.SetValue(1, ~epoch_);
        record.SetValue(2, directFrames_);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(directPeer_, L::memberFlag + directKey_ * 32U), record.template ReinterpretCast<uint8_t>(), 32U);
        directPeer_ = UINT32_MAX;
    }
    // Direct MTE rows and raw URMA rows use the same final slots.
    // Either a per-row tag or the producer's ordered group commit releases them.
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
            directFrames_ = 0U;
            p_->Add(prof::expert_read_bytes, rawBytes);
            p_->Add(prof::raw_members);
            p_->Add(prof::same_host_peer_mte_bytes, rawBytes + 32U);
            CountLink(peer, rawBytes + 32U);
        }
        p_->Add(prof::members_pushed);
    }
    static constexpr uint32_t signalOffset = 192U, prefixOffset = 512U, helperOffset = 224U;
    static constexpr uint32_t rxMaps = 158720U;
    // A four-team owner posts at most sixteen row runs and one route
    // batch. Keep its SHMEM scratch live across all four FP32 slots.
    static constexpr uint32_t retireUb = tableUb + 2U * L::raw;
    static_assert(retireUb + 17U * 320U + 128U <= rxMaps);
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
        WaitFlag<HardEvent::V_S>(s + 1U);
        const uint32_t misses = Format(s).GetValue(0);
        // The short-token receiver already reads a generation record. Put
        // the length there and use the dense codec without frame escapes.
        if (!domainRows_ && (key & 4095U) < 256U) {
            const uint32_t frames = PackedFrames(misses);
            p_->Elapsed(prof::encode_ticks, start);
            FlushDirect();
            const uint32_t bytes = frames ? frames * 512U : rawBytes;
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(peer, L::member + key * L::raw), frames ? Packet(s) : Raw(s), bytes);
            SetFlag<HardEvent::MTE3_MTE2>(s);
            SetFlag<HardEvent::MTE3_S>(4U);
            storing_ |= 1U << s;
            directPeer_ = peer;
            directKey_ = key;
            directFrames_ = frames;
            directSlot_ ^= 1U;
            CountLink(peer, bytes + 32U);
            p_->Add(frames ? prof::packed_members : prof::raw_members);
            p_->Add(prof::same_host_peer_mte_bytes, bytes + 32U);
            p_->Add(prof::members_pushed);
            return;
        }
        const uint32_t frames = WaveCodec::FrameLength(WaveCodec::body + misses);
        p_->Elapsed(prof::encode_ticks, start);
        auto data = domainRows_ || frames != rawFrames ? Packet(s) : Raw(s);
        if (domainRows_) WaitFlag<HardEvent::V_MTE3>(s + 1U);
        else {
            asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(data.GetPhyAddr()), frames, epoch_);
            Fence<HardEvent::V_MTE3>();
        }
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
                if (h < 1024U || peer == rank_ ||
                    (DirectTeam() && (job & 4095U) < 256U && rows <= 512U)) {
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
            asc_vf_call<DescribeBatch>(dim3(current.size * 32U), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base + 1U))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Format(base).GetPhyAddr()),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(ub_[formatUb])), current.keys, current.size, epoch_,
                    wire::OrderedDense(group));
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
    __aicore__ inline void ReadIndex(uint32_t rows, uint32_t lane, uint32_t buckets)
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
                                   reinterpret_cast<__ubuf__ uint32_t*>(flags.GetPhyAddr()), n, buckets);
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
        constexpr uint32_t first = wire::EncoderBuckets(0U), second = wire::EncoderBuckets(1U);
        const uint32_t buckets = i < lanes ? first : second;
        p_->Mark(trace::helper_begin);
        ReadIndex(rows, lane, buckets);
        p_->Mark(trace::index_end);
        const uint32_t peer = Peer(i);
        for (uint32_t order = 0; order < L::groups; ++order) {
            const uint32_t g = wire::MemberOrder(order);
            if (!(buckets & (1U << g))) continue;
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
            } else {
                p_->Add(trace::late_rows, n);
                if constexpr (Profile) if (!(g & 2U)) p_->Add(trace::remote_late, n);
            }
            if constexpr (Profile) {
                if (!(g & 2U)) {
                    p_->Add(trace::remote_candidates, n);
                    p_->Add(trace::remote_packed, packed.rows);
                }
            }
            if (packed.rows && packed.rows < n) {
                DataCopy(ub_[formatUb], Gm(rank_, tx), 64U);
                Fence<HardEvent::MTE2_S>();
            }
        } else if (g < 4U) {
            // Start every first-wave bucket straight
            // from the expert tensor while helpers prepare the next groups.
            p_->Add(trace::launch_rows, n);
        } else {
            const uint32_t prefix = wire::OrderedDense(g) || n < 8U ? 0U : n < 16U ? n / 2U : 8U;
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

    __aicore__ inline void Drain(uint32_t peer)
    {
        p_->First(prof::direct_ready_first);
        const uint64_t start = p_->Clock();
        aclshmemx_udma_qp_quiet(peer, Queue());
        p_->Elapsed(prof::udma_quiet_ticks, start);
        p_->Add(prof::udma_quiets);
        p_->Last(prof::direct_ready_last);
    }
    __aicore__ inline void FinishQueue(uint32_t peer)
    {
        // On 56 cores each sender owns one SQ. Its GM payload and SO
        // sources stay immutable while Final writes a separate output.
        // Smaller teams may issue to another peer on the same queue.
        if (DirectTeam()) drainPeer_ = peer;
        else Drain(peer);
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
        if (team) ReadIndex(rows, i, UINT32_MAX);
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
                // Keep local reads on card. All four first-wave groups
                // use a single ordered commit per nonempty peer bucket.
                if (h < 1024U || peer == rank_) {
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
                SendGroup(peer, g, n, team && wire::OrderedDense(g));
                posted = true;
            }
        }
        FlushDirect();
        ReleaseSlots();
        if (posted) FinishQueue(peer);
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
    // Non-INT8 handles retain the original exchange. A prepacked handle
    // owns all four lengths and plans independently of the rotating banks.
    __aicore__ inline void LoadLengths()
    {
        const uint64_t start = p_->Clock();
        DataCopy(status_.template ReinterpretCast<uint8_t>(), UbxTransport::Tensor(folds_), wire::foldHeaderBytes);
        Fence<HardEvent::MTE2_S>();
        planned_ = status_.GetValue(0) != 0U;
        for (uint32_t role = 0; role < 4U; ++role) lengths_[role] = status_.GetValue(role * 8U) - 1U;
        p_->Elapsed(prof::route_wait_ticks, start);
    }
    __aicore__ inline uint32_t ReadRoutes(uint32_t role)
    {
        activeBs_ = planned_ ? lengths_[role] : Observed(RouteFlag(role), prof::route_wait_ticks);
        lane_ = Source(activeBs_);
        width_ = h;
        const uint32_t n = lane_.count;
        if (n) {
            if (planned_)
                DataCopy(routes_, UbxTransport::Tensor(folds_ + wire::FoldLane(capacity_, role, q_)), RouteBytes(n));
            else
                DataCopy(routes_, Gm(rank_, Routes(role)), RouteBytes(n));
            Fence<HardEvent::MTE2_S>();
        }
        p_->First(prof::route_arrive);
        return n;
    }
    __aicore__ inline uint32_t Mask(uint32_t row, uint32_t role)
    {
        return (routes_.template ReinterpretCast<uint32_t>().GetValue(row * (domainRows_ ? 16U : 10U) + 8U) >> (8U * role)) & 255U;
    }
    __aicore__ inline float Weight(uint32_t row, uint32_t k)
    {
        return routes_.template ReinterpretCast<float>().GetValue(row * (domainRows_ ? 16U : 10U) + k);
    }
    // One source half per reducer. Keep its eight peer masks outside all
    // four input pairs and outside the return queue scratch.
    uint32_t activeRole_ = UINT32_MAX;
    uint32_t loaded_ = 0U, encoded_ = 0U, wave_ = UINT32_MAX, halfReady_ = 0U, halfPacked_ = 0U;
    uint64_t directReady_ = 0U;
    uint32_t frames_ = 0U, prefixes_ = 0U, udmaPeers_ = 0U;
    uint32_t completeRows_ = 0U;
    static constexpr uint32_t snapshotUb = rxMaps + 512U;
    // A Gather alternates two independent sources. Queue the next
    // snapshot while MTE3 drains the current payload or RoCE posts its
    // descriptors. The publication path never waits for the new VF.
    bool queuedWindow_ = false;
    __aicore__ inline bool RowSnapshot(uint32_t t, uint32_t role, const wire::Lane& source)
    {
        return h < 1024U || (t < 32U && source.step);
    }
    __aicore__ inline void IssueWindow(uint32_t j, uint32_t role, const wire::Lane& source,
                                       LocalTensor<uint8_t> routes)
    {
        const uint32_t t = source.token(j), count = source.count - j < 8U ? source.count - j : 8U;
        auto snapshot = ub_[snapshotUb];
        auto* words = reinterpret_cast<__ubuf__ uint32_t*>(Ptr(snapshot));
        auto* slots = reinterpret_cast<__ubuf__ uint32_t*>(LocalRows().GetPhyAddr());
        Fence<HardEvent::S_MTE2>();
        if (RowSnapshot(t, role, source)) {
            const uint32_t step = source.step ? source.step : 1U;
            DataCopy(snapshot, Gm(rank_, L::memberFlag + L::Slot(role, t, 0U) * 32U),
                     DataCopyParams{uint16_t(count), 8U, uint16_t(8U * (step - 1U)), 0U});
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<Snapshot>(dim3(64), words, slots, 8U * count, epoch_);
            return;
        }
        const bool paired = role >= 2U && DirectTeam();
        const uint32_t lo = paired ? wire::ReturnStart(source.count, GetBlockIdx() / lanes) : 0U;
        const uint32_t hi = paired && lo + 2U < count ? lo + 2U : count;
        const uint64_t base = RxTag(0U, L::Group(role, t));
        const DataCopyParams peers{8U, 1U, uint16_t(L::groups * L::directoryBytes / 32U - 1U), 0U};
        DataCopy(snapshot, Gm(rank_, base + signalOffset), peers);
        // The first four groups are raw on all queue owners.
        if (L::Group(role, t) >= 4U)
            DataCopy(snapshot[256U], Gm(rank_, base + mapOffset + ((t >> 3U) & 7U) * 32U), peers);
        DataCopy(snapshot[512U + lo * 256U], Gm(rank_, L::memberFlag + L::Slot(role, t + lo, 0U) * 32U),
                 (hi - lo) * 256U);
        if (!(role & 1U)) {
            const uint32_t key = (role >> 1U) * L::rows + source.index(j + lo);
            DataCopy(snapshot[2560U + lo * 32U], Gm(rank_, L::halfFlag + key * 32U), (hi - lo) * 32U);
        }
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<DecodeWindow>(dim3(64), words,
            reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(routes[j * 40U])), slots,
            reinterpret_cast<__ubuf__ uint32_t*>(HalfOffsets().GetPhyAddr()), lo, hi, role, rank_ & 7U, epoch_);
    }
    __aicore__ inline void StartWave(uint32_t j, uint32_t n, uint32_t role)
    {
        if (activeRole_ == role && wave_ == j / 8U) return;
        activeRole_ = role;
        wave_ = j / 8U;
        loaded_ = encoded_ = halfReady_ = halfPacked_ = completeRows_ = 0U;
        frames_ = prefixes_ = 0U;
        directReady_ = 0U;
        if (domainRows_) {
            frames_ = 255U;
            return;
        }
        const uint64_t begin = p_->Clock();
        if (!queuedWindow_) IssueWindow(j, role, lane_, routes_);
        Fence<HardEvent::V_S>();
        auto snapshot = ub_[snapshotUb];
        auto result = snapshot.template ReinterpretCast<uint32_t>();
        if (RowSnapshot(lane_.token(j), role, lane_)) {
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(256U);
        } else {
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(352U);
            const uint32_t halves = result.GetValue(706U);
            udmaPeers_ |= halves >> 16U;
            halfReady_ = halves & 255U;
            halfPacked_ = result.GetValue(707U);
            completeRows_ = (result.GetValue(708U) | (result.GetValue(709U) << 4U)) & ~((halves >> 8U) & 255U);
            if constexpr (Profile) {
                if (GetBlockIdx() < groupCores)
                    p_->Add(trace::windows, (uint64_t(__builtin_popcountll(directReady_)) << 32U) + 1U);
            }
        }
        queuedWindow_ = false;
        p_->Elapsed(prof::member_poll_ticks, begin);
    }
    __aicore__ inline uint32_t Producer(uint32_t j, uint32_t k)
    {
        const uint32_t peers = routes_.template ReinterpretCast<uint32_t>().GetValue(j * (domainRows_ ? 16U : 10U) + 9U);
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
        if (domainRows_) return FrameReady(L::frames + uint64_t(slot) * L::frameStride, i);
        if (h < 1024U || p == (rank_ & 7U) || t < 32U) {
            // Sender row counts can differ. A queue producer covers its
            // whole raw group with one SO. A smaller producer still uses
            // the per-row tag, including its lossless format and fallback.
            const bool batch = h >= 1024U && p != (rank_ & 7U);
            uint32_t format = 0U;
            if (!batch || !(loaded_ & bit)) {
                if (Probe(L::memberFlag + slot * 32U, prof::member_poll_ticks)) {
                    format = status_.GetValue(2);
                } else {
                    if (!batch || !Probe(RxTag(p, L::Group(role, t)) + signalOffset, prof::member_poll_ticks))
                        return false;
                    loaded_ |= bit;
                    udmaPeers_ |= bit;
                }
            }
            LocalRows().SetValue(i, format);
            directReady_ |= 1ULL << i;
            return true;
        }
        const uint32_t group = L::Group(role, t), word = (t >> 3U) & 7U;
        const uint64_t tag = RxTag(p, group);
        const uint64_t framedAt = L::frames + uint64_t(slot) * L::frameStride;
        if (frames_ & bit) return FrameReady(framedAt, i);
        if (!(loaded_ & bit)) {
            if (Probe(tag + signalOffset, prof::member_poll_ticks)) {
                udmaPeers_ |= bit;
                const uint32_t format = status_.GetValue(2);
                if (format && !(encoded_ & bit)) {
                    if (!ReadMap(p, tag, word, false)) return false;
                    encoded_ |= bit;
                }
                loaded_ |= bit;
            } else if (!(encoded_ & bit)) {
                const bool rolling = group >= 4U && !wire::OrderedDense(group);
                if (rolling && ReadMap(p, tag, word, false)) encoded_ |= bit;
                else if (!(prefixes_ & bit)) {
                    if (rolling && ReadMap(p, tag, word, true)) prefixes_ |= bit;
                    else if (udmaPeers_ & bit) return false;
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
                p_->Add(GetBlockIdx() >= groupCores ? prof::first_wqe : trace::prefix_used);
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
        if (domainRows_) {
            const uint32_t offset = HalfKey(role, j) * L::frameStride;
            const uint32_t n = FrameGeneration(L::pairHalf + offset);
            if (!n) return false;
            halfReady_ |= bit;
            HalfOffsets().SetValue(j & 7U, offset);
            halfPacked_ |= (n == rawFrames ? 0U : n) << (4U * (j & 7U));
            return true;
        }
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
    __aicore__ inline uint32_t TryPick(uint32_t role, uint32_t first, uint32_t pending, bool snapshot)
    {
        uint32_t best = UINT32_MAX, take = 0U;
        for (; pending; pending &= pending - 1U) {
            const uint32_t j = first + uint32_t(__builtin_ctz(pending));
            const uint32_t mask = Mask(j, role) & ~(Saved(role, j) ? heldMask_ : 0U);
            const uint32_t prefix = snapshot ?
                wire::ReadyPrefix(mask, uint32_t(directReady_ >> ((j & 7U) * 8U))) : Prefix(role, j, mask);
            if (prefix == mask && (role != 2U || !Mask(j, 3U) ||
                (snapshot ? (halfReady_ & (1U << (j & 7U))) != 0U : HalfReady(role, j)))) return j;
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
        const uint32_t i = (j & 7U) * 8U + k;
        while (!SlotReady(role, j, k)) {}
        const uint32_t info = LocalRows().GetValue(i);
        uint32_t packed = 0U;
        if (!domainRows_ && (h < 1024U || p == (rank_ & 7U) || t < 32U)) {
            const uint32_t offset = lane_.part * width_ * 2U;
            if (p == (rank_ & 7U)) {
                DataCopy(out, UbxTransport::Tensor(expert_ + uint64_t(info - firstLocal) * rawBytes + offset), width_ * 2U);
                p_->Add(prof::local_mte_bytes, width_ * 2U);
            } else {
                packed = info;
                DataCopy(out, Payload(rank_, L::member + slot * L::raw + offset), packed ? packed * 512U : width_ * 2U);
            }
        } else {
            if (!info) {
                DataCopy(out, Payload(rank_, L::member + slot * L::raw), rawBytes);
            } else if (!(frames_ & (1U << p)) && wire::OrderedDense(L::Group(role, t))) {
                // The peer's ordered commit covers both directory and data.
                // The original codec image goes straight into the reducer.
                packed = info & 255U;
                const uint64_t at = Rx(p, L::Group(role, t)) + uint64_t(info >> 8U) * 512U;
                DataCopy(out, Payload(rank_, at), packed * 512U);
                p_->Add(GetBlockIdx() >= groupCores ? prof::last_wqe : trace::frame_rows, 1ULL << 32U);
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
                p_->Add(GetBlockIdx() >= groupCores ? prof::last_wqe : trace::frame_rows);
            }
        }
        if constexpr (Profile) {
            const uint32_t core = GetBlockIdx();
            if (core >= groupCores) WaveEnd(prof::subtotal_post0, t / 64U);
            else if (role) WaveEnd(prof::member_seen0, t / 64U);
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
    __aicore__ inline void ReduceHalf(uint32_t role, uint32_t row, uint32_t mask, bool first = true,
                                      uint32_t other = 0U)
    {
        if (!mask && !other) return;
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
            if (other) {
                const bool packed = LoadHalf(role, row, a_);
                Fence<HardEvent::MTE2_V>();
                Fold(a_, first, packed, Contribution(row, other));
                Fence<HardEvent::V_MTE2>();
            }
            return;
        }
        // The other half follows every live K slot. It represents at least
        // one slot, so a mixed row still fits in four pairs. An odd K tail
        // now shares its MTE2 completion and FP32 accumulator with the half.
        if (other) {
            if constexpr (Profile) {
                const bool paired = __builtin_popcount(mask) & 1U;
                p_->Add(trace::host_inputs, 1ULL | (uint64_t(paired) << 16U) |
                        (uint64_t(!first) << 32U) | (uint64_t(!mask) << 48U));
            }
            mask |= 1U << 8U;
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
            const bool pa = ka == 8U ? LoadHalf(role, row, x) : LoadMember(role, row, ka, x);
            const float wa = ka == 8U ? Contribution(row, other) : Weight(row, ka);
            if (mask) {
                const uint32_t kb = __builtin_ctz(mask);
                mask &= mask - 1U;
                const bool pb = kb == 8U ? LoadHalf(role, row, y) : LoadMember(role, row, kb, y);
                const float wb = kb == 8U ? Contribution(row, other) : Weight(row, kb);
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
    __aicore__ inline void Resume(uint32_t role, uint32_t j, uint32_t mask, uint32_t other = 0U)
    {
        const bool held = Saved(role, j);
        sum_ = ub_[held ? 81920U : 34816U].template ReinterpretCast<float>();
        ReduceHalf(role, j, mask & ~(held ? heldMask_ : 0U), !held, other);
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
    // Slots 0 and 1 stay live across the next reduction. Slot 2 aliases
    // the input arena and is only used last. One BF16 rounding precedes
    // lossless coding at every batch size. The fallback uses that same row.
    __aicore__ inline uint32_t IssueSum(uint32_t pos)
    {
        auto data = RunRaw(pos);
        PipeBarrier<PIPE_V>();
        Cast(data.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
        if constexpr (h < 1024U) {
            Fence<HardEvent::V_MTE3>();
            return 0U;
        }
        PipeBarrier<PIPE_V>();
        if (domainRows_) WaveCodec::Encode<false, true>(Ptr(data), Ptr(RunPacket(pos)),
            reinterpret_cast<__ubuf__ uint32_t*>(Format(pos).GetPhyAddr()), epoch_);
        else WaveCodec::Encode<false>(Ptr(data), Ptr(RunPacket(pos)),
                                     reinterpret_cast<__ubuf__ uint32_t*>(Format(pos).GetPhyAddr()));
        SetFlag<HardEvent::V_S>(pos + 4U);
        SetFlag<HardEvent::V_MTE3>(pos + 4U);
        return UINT32_MAX;
    }
    uint64_t returnWait_ = 0U;
    template<bool Roce>
    __aicore__ inline uint32_t ConsumeSum(uint32_t pos, LocalTensor<uint8_t>& data)
    {
        const uint64_t start = p_->Clock();
        WaitFlag<HardEvent::V_S>(pos + 4U);
        const uint32_t packed = PackedFrames(Format(pos).GetValue(0));
        if constexpr (Profile) {
            const uint64_t ticks = p_->Clock() - start;
            p_->Add(prof::encode_ticks, ticks);
            if constexpr (Roce) returnWait_ += ticks;
        }
        WaitFlag<HardEvent::V_MTE3>(pos + 4U);
        if (packed) data = RunPacket(pos);
        return packed;
    }
    __aicore__ inline uint32_t PrepareHalf(uint32_t role, uint32_t j, uint32_t pos)
    {
        const uint32_t mask = Mask(j, role);
        auto data = RunRaw(pos);
        if (Single(mask)) {
            const uint32_t frames = LoadMember(role, j, __builtin_ctz(mask), data);
            Fence<HardEvent::MTE2_MTE3>();
            return frames;
        }
        Resume(role, j, mask);
        return IssueSum(pos);
    }
    uint32_t halfFormat_ = 0U;
    __aicore__ inline uint32_t StoreHalf(uint32_t role, uint32_t j, uint32_t pos, uint32_t offset,
                                       bool queue, uint32_t packed)
    {
        auto data = RunRaw(pos);
        if (packed == UINT32_MAX) packed = ConsumeSum<false>(pos, data);
        if constexpr (Profile) if (!Single(Mask(j, role))) {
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
        // The previous batch can still be reading the tag bank. Write
        // these fields into the register descriptor until its stores retire.
        halfFormat_ |= packed << (4U * pos);
        if constexpr (Profile) {
            if (GetBlockIdx() >= groupCores) p_->Add(trace::relay_total, (uint64_t(bytes) << 32U) | 1U);
            else {
                p_->Add(prof::partial_tokens);
                p_->Add(trace::half_bytes, bytes);
            }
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
        __aicore__ inline void Miss(uint32_t first) { tried = wire::MissedWindow(todo, tried, first); }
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
        const bool refresh = activeRole_ != role || wave_ != first / 8U;
        const bool usedPrefetch = queuedWindow_;
        StartWave(first, lane_.count, role);
        uint32_t pending = work.Rows(first);
        if (pending & completeRows_) {
            if constexpr (Profile) {
                if (role >= 2U && usedPrefetch) p_->Add(trace::incremental, 1ULL << 48U);
            }
            return first + uint32_t(__builtin_ctz(pending & completeRows_));
        }
        // Bound time spent on a blocked wave. Rotate misses within each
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
        // A new snapshot already covers every possible input for this
        // ordered bucket. A revisit without a fresh DMA must poll again.
        const uint32_t token = lane_.token(first);
        const bool cached = refresh && h >= 1024U && token >= 32U && udmaPeers_ == 255U &&
                            wire::OrderedDense(L::Group(role, token));
        const uint32_t j = TryPick(role, first, pending, cached);
        if (j == UINT32_MAX) work.Miss(first);
        return j;
    }
    // An outstanding read always belongs to the next nonempty role.
    // Its pending set cannot change until the next Choose on this core.
    __aicore__ inline void PrefetchOther(RouteSet& next, uint32_t role)
    {
        if (!next.work.todo || next.lane.step || !DirectTeam()) return;
        const uint32_t first = next.work.Next();
        IssueWindow(first, role, next.lane, ub_[role == 2U ? hostRoutesUb : halfRoutesUb]);
        queuedWindow_ = true;
        if constexpr (Profile) p_->Add(trace::incremental, 1ULL << (role == 2U ? 16U : 32U));
    }
    __aicore__ inline void SendHalf(uint32_t role, Pending& work, uint32_t j, bool& posted,
                                    RouteSet* owner = nullptr)
    {
        const uint32_t key = HalfKey(role, j), offset = key * L::raw, first = j & ~7U;
#if defined(DEEPEP_EP32_UDMA)
        // The local relay team reuses the compressor cores, with independent
        // UDMA queues 8..23. The RoCE owners relay directly from UB.
        const bool queue = GetBlockIdx() >= groupCores && activeBs_ >= 256U;
        const uint32_t peer = rank_ ^ 8U;
#else
        constexpr bool queue = false;
#endif
        uint32_t r = j, bytes = 0U, previous = 0U;
        halfFormat_ = 0U;
        const uint32_t limit = queue ? (posted ? 3U : 1U) : activeBs_ >= 256U ? 2U : 1U;
        do {
            const uint32_t pos = r - j;
            const uint32_t current = PrepareHalf(role, r, pos);
            if (pos) bytes += StoreHalf(role, r - 1U, pos - 1U, offset + bytes, queue, previous);
            previous = current;
            ++r;
        } while (r - j < limit && r < first + 8U &&
                 (work.Rows(first) & (1U << (r & 7U))) &&
                 ((completeRows_ & (1U << (r & 7U))) || (queue && Ready(role, r))));
        const uint32_t rows = r - j;
        // Snapshot DMA uses neither the codec status nor the row buffers.
        if (owner) PrefetchOther(*owner, 2U);
        bytes += StoreHalf(role, r - 1U, rows - 1U, offset + bytes, queue, previous);
        work.Finish(first, ((1U << rows) - 1U) << (j & 7U));
        const uint32_t marks = rows * 32U;
        // MTE-only relays publish a single contiguous ready range after
        // all its payloads. Never wait for a second token to fill a pair.
        if (!queue) {
            const uint64_t start = p_->Clock();
            Fence<HardEvent::MTE3_S>();
            p_->Elapsed(trace::stage_fence_ticks, start);
        }
        uint32_t at = offset;
        for (uint32_t i = 0; i < rows; ++i) {
            const uint32_t frames = (halfFormat_ >> (4U * i)) & 15U;
            auto mark = tag_[i * 8U];
            mark.SetValue(0, epoch_);
            mark.SetValue(1, ~epoch_);
            mark.SetValue(2, frames);
            mark.SetValue(3, at);
            at += frames ? frames * 512U : width_ * 2U;
        }
        Fence<HardEvent::S_MTE3>();
        if (!queue)
            DataCopy(Gm(rank_ ^ 8U, L::halfFlag + key * 32U), tag_.template ReinterpretCast<uint8_t>(), marks);
#if defined(DEEPEP_EP32_UDMA)
        else {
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
        if (role || GetBlockIdx() >= groupCores) WaveEnd(prof::half_seen0, j / 8U);
        else if constexpr (Profile) {
            // Keep the remote and final local half reads separate.
            if (j / 8U == 7U) p_->Mark(trace::final_half);
        }
        if (domainRows_) {
            const uint32_t n = packed ? packed : rawFrames;
            const uint32_t bytes = n * 512U;
            DataCopy(out, Payload(rank_, L::pairHalf + offset), packed ? bytes : L::raw);
            auto last = packed ? out[bytes - 512U] : ub_[flagScratch];
            if (!packed) DataCopy(last, Payload(rank_, L::pairHalf + offset + L::raw), 512U);
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<UnstampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(out)),
                reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(last)), n);
            Fence<HardEvent::V_MTE2>();
        } else DataCopy(out, Payload(rank_, L::halfData + offset), packed ? packed * 512U : width_ * 2U);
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
    __aicore__ inline uint32_t PrepareReturn(uint32_t j, uint32_t pos)
    {
        const uint32_t own = Mask(j, 2U), other = Mask(j, 3U);
        if (!own || (!other && Single(own))) {
            // Preserve the existing format and avoid re-encoding a forwarded row.
            auto data = RunRaw(pos);
            const uint32_t frames = own ? LoadMember(2U, j, __builtin_ctz(own), data) : LoadHalf(2U, j, data);
            Fence<HardEvent::MTE2_MTE3>();
            return frames;
        }
        Resume(2U, j, own, other);
        return IssueSum(pos);
    }
    __aicore__ inline uint32_t StoreReturn(uint32_t j, uint32_t pos, uint64_t dst, uint32_t& formats, uint32_t packed)
    {
        auto data = RunRaw(pos);
        if (packed == UINT32_MAX) packed = ConsumeSum<true>(pos, data);
        const uint32_t bytes = packed ? packed * 512U : width_ * 2U;
        // A run contains up to three ready rows in increasing slot order. Zero is absent,
        // 1 means raw. Larger values encode the number of complete frames.
        formats |= wire::RunField(j, packed);
        DataCopy(Payload(rank_, dst), data, bytes);
        p_->Add(packed ? prof::packed_returns : prof::raw_returns);
        return bytes;
    }
    // SHMEM reserves 64 + 128 * 2 bytes for a two-operation batch. Each
    // descriptor pair, source and tag stays private until this QP's Quiet.
    uint64_t lastPost_ = 0U, maxGap_ = 0U, supplyBegin_ = 0U, initCycle_ = 0U;
    uint32_t traceRun_ = 0U;
    __aicore__ inline uint64_t Quanta(uint64_t ticks, uint32_t bits)
    {
        const uint64_t cap = (1ULL << bits) - 1U;
        return ticks / 16U < cap ? ticks / 16U : cap;
    }
    // A direct Gather owns at most 16 returns. Reuse only the scatter
    // counters it never writes. Durations are in 16-cycle units, with
    // saturation decoded explicitly by the offline report.
    __aicore__ inline void TracePost(uint64_t issue, uint64_t post, uint32_t bytes, uint32_t rows)
    {
        constexpr prof::Field slotsByRun[] = {
            prof::direct_begin, prof::direct_end, prof::direct_ready_first, prof::direct_ready_last,
            prof::member_clear_ticks, prof::same_host_rdma_bytes, prof::fm_bytes, prof::udma_batches,
            prof::udma_rows, prof::udma_quiets, prof::udma_quiet_ticks, prof::fm_first,
            prof::fm_last, prof::clos_first, prof::clos_last, prof::udma_bytes};
        const uint64_t value = Quanta(post - initCycle_, 17U) | (uint64_t(bytes / 32U) << 17U) |
            (Quanta(issue - supplyBegin_, 13U) << 27U) | (Quanta(returnWait_, 11U) << 40U) |
            (Quanta(post - issue, 11U) << 51U) | (uint64_t(rows) << 62U);
        p_->Set(slotsByRun[traceRun_++], value);
    }
    __aicore__ inline void PostRun(uint32_t off, uint32_t tag, uint32_t bytes, uint32_t formats, uint32_t rows)
    {
        const uint32_t peer = rank_ ^ 16U;
        auto* local = args_->peerMems[rank_] + bank_;
        auto* work = Ptr(scratch_[issued_]);
        issued_ += 320U;
        auto marker = ub_[formatUb + 768U].template ReinterpretCast<uint32_t>();
        marker.SetValue(0, epoch_);
        marker.SetValue(1, ~epoch_);
        marker.SetValue(2, formats);
        marker.SetValue(3, ((off / (width_ * 2U)) << 16U) | bytes);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(rank_, L::txFlag + tag), ub_[formatUb + 768U], 32U);
        aclshmemx_submit_state_t batch{};
        const uint64_t begin = p_->Clock();
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rx + off),
            local + L::tx + off, work, bytes, peer, GetBlockIdx(), 7U, aclshmemx_defer_t(batch));
        // The first descriptor overlaps the GM stores. Only the ordered
        // marker may publish the pair, after both local sources are visible.
        const uint64_t start = p_->Clock();
        Fence<HardEvent::MTE3_S>();
        p_->Elapsed(trace::stage_fence_ticks, start);
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rxFlag + tag),
            local + L::txFlag + tag, work, 32U, peer, GetBlockIdx(), 7U, aclshmemx_submit_t(batch));
        p_->Elapsed(trace::udma_issue_ticks, begin);
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes + 32U);
        p_->Add(prof::rdma_packets, 2U);
        if constexpr (Profile) {
            const uint64_t now = p_->Clock();
            if (lastPost_ && now - lastPost_ > maxGap_) maxGap_ = now - lastPost_;
            lastPost_ = now;
            if (DirectTeam()) TracePost(begin, now, bytes, rows);
            p_->Set(trace::post_gap, maxGap_);
            p_->Add(trace::returns_bytes, bytes);
            p_->Add(trace::return_runs, 1ULL << ((rows - 1U) * 16U));
            if (rows > 1U) {
                p_->Add(prof::merged_returns);
                const uint32_t slots = wire::RunMask(formats);
                if (slots != (((1U << rows) - 1U) << __builtin_ctz(slots)))
                    p_->Add(trace::return_runs, 1ULL << 48U);
            }
            p_->First(prof::partial_send_first);
            p_->Last(prof::partial_send_last);
        }
    }
    // The 56-AIV shape has one physical QP per block. Each of the
    // four teams owns disjoint rows in a common eight-token window.
    __aicore__ inline bool DirectTeam() { return GetBlockNum() == 56U; }
    __aicore__ inline bool FramedReturn() {
        return domainRows_ || (h == 4096U && DirectTeam() && lane_.step == lanes);
    }
    // Each short QP owns at most one token. Keep its packet in the
    // symmetric TX bank until the ordinary per-SQ Quiet at kernel exit.
    __aicore__ inline void PostFramed(uint32_t j)
    {
        const uint32_t peer = rank_ ^ 16U;
        const uint32_t off = (domainRows_ ? lane_.token(j) : lane_.ReturnSlot(j)) * L::frameStride;
        auto data = RunRaw(0U);
        uint32_t n = rawFrames;
        const uint32_t forwarded = PrepareReturn(j, 0U);
        if (forwarded == UINT32_MAX) {
            const uint64_t wait = p_->Clock();
            WaitFlag<HardEvent::V_S>(4U);
            n = WaveCodec::FrameLength(WaveCodec::body + Format(0U).GetValue(0));
            if constexpr (Profile) {
                returnWait_ = p_->Clock() - wait;
                p_->Add(prof::encode_ticks, returnWait_);
            }
            WaitFlag<HardEvent::V_MTE3>(4U);
            if (domainRows_ || n != rawFrames) data = RunPacket(0U);
            PipeBarrier<PIPE_V>();
        } else {
            // A sole remote member or a staged half retains its format.
            n = forwarded ? forwarded : rawFrames;
            Fence<HardEvent::MTE2_V>();
        }
        if (!domainRows_ || forwarded != UINT32_MAX) {
            asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(data)), n, epoch_);
            Fence<HardEvent::V_MTE3>();
        }
        const uint32_t bytes = n * 512U;
        DataCopy(Payload(rank_, (domainRows_ ? L::pairTx : L::shortTx) + off), data, bytes);
        const uint64_t begin = p_->Clock();
        auto* target = UbxTransport::RemoteAddress(args_, peer, bank_ + (domainRows_ ? L::pairRx : L::shortRx) + off);
        auto* src = args_->peerMems[rank_] + bank_ + (domainRows_ ? L::pairTx : L::shortTx) + off;
        Fence<HardEvent::MTE3_S>();
        p_->Elapsed(trace::stage_fence_ticks, begin);
        aclshmemx_roce_qp_put_nbi(target, src, Ptr(scratch_[issued_]), bytes, peer, GetBlockIdx(), 7U);
        issued_ += 320U;
        p_->Elapsed(trace::udma_issue_ticks, begin);
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes);
        p_->Add(prof::rdma_packets);
        p_->Add(n == rawFrames ? prof::raw_returns : prof::packed_returns);
        if constexpr (Profile) {
            TracePost(begin, p_->Clock(), bytes, 1U);
            p_->Add(trace::returns_bytes, bytes);
            p_->Add(trace::return_runs, 1U);
            p_->First(prof::partial_send_first);
            p_->Last(prof::partial_send_last);
        }
    }
    __aicore__ inline void ProduceRun(Pending& work, uint64_t original, uint32_t j, uint32_t limit,
                                      RouteSet& relay)
    {
        const uint32_t first = j & ~7U;
        const uint32_t base = DirectTeam() ? wire::ReturnStart(lane_.count, GetBlockIdx() / lanes) : 0U;
        const uint32_t cursor = first + base + __builtin_popcount(uint32_t((original ^ work.todo) >> first) & 255U);
        const uint32_t head = lane_.ReturnSlot(cursor);
        const uint32_t off = head * width_ * 2U, tag = lane_.ReturnSlot(j) * 32U;
        uint32_t formats = 0U, bytes = 0U, r = j, rows = 0U;
        uint32_t previous = 0U, prior = 0U;
        if constexpr (Profile) {
            supplyBegin_ = p_->Clock();
            returnWait_ = 0U;
        }
        if (FramedReturn()) {
            work.Finish(first, 1U << (j & 7U));
            PostFramed(j);
            PrefetchOther(relay, 3U);
            WaveEnd(prof::subtotal_post0, first / 8U);
            return;
        }
        do {
            const uint32_t bit = 1U << (r & 7U);
            work.Finish(first, bit);
            // Issue the next ready row before reading the previous VF's
            // length. Never hold a sendable packet for an unready sibling.
            const uint32_t current = PrepareReturn(r, rows);
            if (rows) bytes += StoreReturn(prior, rows - 1U, L::tx + off + bytes, formats, previous);
            previous = current;
            prior = r;
            const uint32_t candidates = ++rows < limit ? work.Rows(first) & ~(bit - 1U) : 0U;
            joinRow_ = UINT32_MAX;
            if (candidates) FindReturn(candidates);
            r = joinRow_;
        } while (r != UINT32_MAX);
        PrefetchOther(relay, 3U);
        bytes += StoreReturn(prior, rows - 1U, L::tx + off + bytes, formats, previous);
        PostRun(off, tag, bytes, formats, rows);
        WaveEnd(prof::subtotal_post0, first / 8U);
    }

    // No ticket exchange or second scan of produced results. The worker
    // holding a completed subtotal also owns the RDMA SQ and the run buffer.
    __aicore__ inline void Gather()
    {
        const uint32_t team = GetBlockIdx() / lanes;
        const bool parallel = DirectTeam();
        scratch_ = ub_[parallel ? retireUb : tableUb];
        routes_ = ub_[hostRoutesUb];
        if (!team) {
            if (!planned_) PublishRoutes();
            else if (bs_ > 64U) Publish(rank_, RouteFlag(0U), 0U);
        }
        bool ownerWork = true, relayWork = parallel;
        uint32_t relayTeam = team;
        if (planned_ && parallel) {
            const uint32_t a = Source(lengths_[2]).count, b = Source(lengths_[3]).count;
            relayTeam = wire::RelayTeam(lengths_[3], team);
            ownerWork = wire::ReturnStart(a, team) < a;
            relayWork = wire::ReturnStart(b, relayTeam) < b;
            if (!ownerWork && !relayWork) return;
        }
        // Launch both independent plan reads before the first scalar
        // access. The active masks and addresses remain source-specific.
        if (planned_ && parallel && relayWork) {
            const uint32_t n = Source(lengths_[3]).count;
            DataCopy(ub_[halfRoutesUb], UbxTransport::Tensor(folds_ + wire::FoldLane(capacity_, 3U, q_)), RouteBytes(n));
        }
        const uint32_t n = ownerWork ? ReadRoutes(2U) : 0U;
        if (!team && !planned_) ForwardRoutes(3U, n);
        p_->Mark(prof::partial_begin);
        RouteSet host, relay;
        host.bs = activeBs_;
        host.lane = lane_;
        const uint64_t original = ActiveRows(2U, n) & (parallel ? wire::ReturnRows(n, team) : ~0ULL);
        host.work.todo = original;
        if (relayWork) {
            // Neither this half nor the paired owner waits for another
            // wave. Relay tasks only depend on expert rows.
            routes_ = ub_[halfRoutesUb];
            uint32_t count;
            if (planned_ && parallel) {
                if (!ownerWork) {
                    Fence<HardEvent::MTE2_S>();
                    p_->First(prof::route_arrive);
                }
                activeBs_ = lengths_[3];
                lane_ = Source(activeBs_);
                count = lane_.count;
            } else count = ReadRoutes(3U);
            relay.bs = activeBs_;
            relay.lane = lane_;
            relay.work.todo = ActiveRows(3U, count) & wire::ReturnRows(count, relayTeam);
        }
        bool posted = false, preferRelay = true;
        uint32_t limit = 1U;
        while (host.work.todo || relay.work.todo) {
            for (uint32_t attempt = 0; attempt < 2U; ++attempt) {
                const bool other = preferRelay != (attempt != 0U);
                auto& set = other ? relay : host;
                if (!set.work.todo) continue;
                SelectSet(set, other ? halfRoutesUb : hostRoutesUb);
                const uint32_t j = Choose(set.work, other ? 3U : 2U);
                if (j == UINT32_MAX) continue;
                if (other) SendHalf(3U, set.work, j, posted, &host);
                else {
                    ProduceRun(set.work, original, j, limit, relay);
                    limit = parallel ? 2U : 3U;
                }
                preferRelay = !other;
                break;
            }
        }
        p_->Mark(prof::partial_end);
    }
    __aicore__ inline void Retire()
    {
        if (issued_) {
            p_->Mark(prof::quiet_begin);
            UbxTransport::Quiet(rank_ ^ 16U, scratch_[issued_]);
            p_->Mark(prof::quiet_end);
        }
    }

    // The local relay is independent of the inter-host SUM. Compressors
    // retire their own UB slots before taking on this part of the scatter.
    __aicore__ inline void Relay(uint32_t role, uint64_t mask)
    {
        routes_ = ub_[halfRoutesUb];
        scratch_ = ub_[tableUb];
        const uint32_t n = ReadRoutes(role);
        Pending work{ActiveRows(role, n) & mask};
        bool posted = false;
        while (work.todo) {
            const uint32_t j = Choose(work, role);
            if (j != UINT32_MAX) SendHalf(role, work, j, posted);
        }
#if defined(DEEPEP_EP32_UDMA)
        if (posted) FinishQueue(rank_ ^ 8U);
#endif
        Fence<HardEvent::MTE3_S>();
    }

    // Read actual headers, never wait on an interior row. Its offset is the sum
    // of the preceding lengths in that run, not a fixed slot stride.
    struct Returns {
        uint32_t formats = 0U;
        uint32_t offset[8];
    };
    __aicore__ inline uint32_t ShortOutput() { return 3U - GetBlockIdx() / lanes; }
    __aicore__ inline void ObserveRuns(Returns& runs, uint32_t first, uint32_t count)
    {
        const uint64_t start = p_->Clock();
        if (domainRows_) {
            for (uint32_t i = 0; i < count; ++i) {
                if (wire::RunFormat(runs.formats, i) || !(Mask(first+i, 2U) | Mask(first+i, 3U))) continue;
                const uint32_t off = lane_.token(first+i) * L::frameStride;
                const uint32_t n = FrameGeneration(L::pairRx + off);
                if (!n) continue;
                runs.formats |= (n == rawFrames ? 1U : n) << (4U * i);
                runs.offset[i] = off;
                WaveEnd(prof::subtotal_seen0, first / 8U);
                p_->First(prof::remote_ready_first);
                p_->Last(prof::remote_ready_last);
            }
            p_->Elapsed(prof::final_poll_ticks, start);
            return;
        }
        if (FramedReturn()) {
            // The first 32 AIVs each own at most one output here.
            // Probe only that row, including its uncompressed escape.
            const uint32_t i = ShortOutput();
            const uint32_t off = lane_.ReturnSlot(first + i) * L::frameStride;
            auto snapshot = ub_[flagScratch];
            Fence<HardEvent::S_MTE2>();
            DataCopy(snapshot, Gm(rank_, (domainRows_ ? L::pairRx : L::shortRx) + off + 480U), DataCopyParams{17U, 1U, 15U, 0U});
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<FrameMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(snapshot)), epoch_);
            Fence<HardEvent::V_S>();
            const uint32_t n = snapshot.template ReinterpretCast<uint32_t>().GetValue(0);
            if (n) {
                runs.formats |= (n == rawFrames ? 1U : n) << (4U * i);
                runs.offset[i] = off;
                WaveEnd(prof::subtotal_seen0, first / 8U);
                p_->First(prof::remote_ready_first);
                p_->Last(prof::remote_ready_last);
            }
            p_->Elapsed(prof::final_poll_ticks, start);
            return;
        }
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
        // The last two sums reuse the prefix and retired scratch slots.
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
                const uint32_t shift = core < groupCores ? 16U : 0U;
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
            if (FramedReturn()) {
                const uint32_t n = format == 1U ? rawFrames : format;
                DataCopy(a_, Payload(rank_, (domainRows_ ? L::pairRx : L::shortRx) + runs.offset[i]), n * 512U);
                Fence<HardEvent::MTE2_V>();
                asc_vf_call<UnstampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(a_)),
                    reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(a_[(n - 1U) * 512U])), n);
                PipeBarrier<PIPE_V>();
            } else DataCopy(a_, Payload(rank_, L::rx + runs.offset[i]), wire::RowBytes(format, width_));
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
        // Use the otherwise idle gather teams for a single independent
        // output each. Team 3 still starts first on a one-token source.
        const bool spread = h == 4096U && DirectTeam() && bs_ <= 32U;
        if (spread) {
            if (GetBlockIdx() >= groupCores || ShortOutput() >= Source(bs_).count) return;
            worker = 0U;
        }
        // Short lanes fit in the four resident accumulators. Start the first
        // tile on the early team and keep both windows live on a stall.
        if (worker && bs_ <= 64U) return;
        routes_ = ub_[halfRoutesUb];
        const uint32_t n = ReadRoutes(0U);
        if (!n || (worker && n <= 8U)) return;
        // Tickets are per Combine launch, never part of the immutable handle.
        // Small batches have no thieves and need no counter or publication.
        if (planned_ && n > 8U) Await(RouteFlag(0U));
        const uint64_t offset = planned_ ? RouteFlag(0U) + 8U : Routes(0U) + RouteBytes(n);
        auto* ticket = reinterpret_cast<__gm__ uint32_t*>(args_->peerMems[rank_] + bank_ + offset);
        p_->Mark(prof::source_begin);
        // Once the four live FP32 sums fill UB, refill individual slots
        // as they finish. No partial sum spills to GM. On long lanes the
        // earliest available cores take wave zero as well as later work.
        OutputTile tiles[2];
        uint32_t busy = 0U, live = 0U, w = 0U;
        bool exhausted = n <= 8U;
        constexpr uint32_t residentRows = (retireUb - tableUb) / (sizeof(float) * h) + 3U;
        if (spread) {
            BeginTile(tiles[0], 0U, n, 1U << ShortOutput());
            live = 1U;
        } else if (exhausted) {
            const bool all = n > 2U && n <= residentRows && n <= 4U;
            BeginTile(tiles[0], 0U, n, all ? 3U : 255U);
            if (all) BeginTile(tiles[1], 0U, n, 12U);
            live = all ? 3U : 1U;
        }
        while (live || !exhausted) {
            auto& tile = tiles[w];
            if (!(live & (1U << w))) {
                const uint32_t job = __asc_aicore::asc_atomic_add(ticket, 1U);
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
#if defined(DEEPEP_EP32_UDMA)
            // Retire once after the first complete tile, before stealing more work.
            if (!tile.live && !exhausted && drainPeer_ != UINT32_MAX) {
                Drain(drainPeer_);
                drainPeer_ = UINT32_MAX;
            }
#endif
            if (!tile.live) {
                live &= ~(1U << w);
                if (live) w ^= 1U;
            } else if (!progress && (!exhausted || live == 3U)) w ^= 1U;
        }
        for (; busy; busy &= busy - 1U) WaitFlag<HardEvent::MTE3_V>(uint32_t(__builtin_ctz(busy)));
        p_->Mark(prof::output_done);
    }

    // Pair8 on the existing SHMEM banks. Keep the public Dispatch handle
    // immutable: read its original K weights instead of duplicating them
    // in the member payload. All physical QPs retain one submitting core.
    __aicore__ inline uint32_t FrameGeneration(uint64_t at)
    {
        auto flags = ub_[flagScratch];
        Fence<HardEvent::S_MTE2>();
        DataCopy(flags, Gm(rank_, at + 480U), DataCopyParams{17U, 1U, 15U, 0U});
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<FrameMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(flags)), epoch_);
        Fence<HardEvent::V_S>();
        return flags.template ReinterpretCast<uint32_t>().GetValue(0);
    }

    // Two 64-row pages at a time. The input is the real (rank, token, K)
    // stream supplied by Dispatch, so arbitrary empty experts remain valid.
    __aicore__ inline void ScatterDomain(uint32_t total, uint32_t sender, bool remote)
    {
        const auto range = wire::DomainRows(total, sender, remote);
        if (range.begin == range.end) return;
        constexpr uint32_t page = 64U;
        auto ids = ub_[indexUb].template ReinterpretCast<int32_t>();
        GlobalTensor<int32_t> src;
        src.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        uint32_t jobs[slots], issued = 0U, sent = 0U;
        for (uint32_t base = range.begin, bank = 0U; base < range.end; base += page, bank ^= 1U) {
            const uint32_t rows = range.end - base < page ? range.end - base : page;
            if (base == range.begin) {
                DataCopyPad(ids, src[base * 3U], {1U, rows * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0U});
                SetFlag<HardEvent::MTE2_S>(5U);
            }
            const uint32_t next = base + rows;
            if (next < range.end) {
                const uint32_t n = range.end - next < page ? range.end - next : page;
                Fence<HardEvent::S_MTE2>();
                DataCopyPad(ids[(bank ^ 1U) * page * 3U], src[next * 3U],
                            {1U, n * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0U});
                SetFlag<HardEvent::MTE2_S>(5U + (bank ^ 1U));
            }
            WaitFlag<HardEvent::MTE2_S>(5U + bank);
            for (uint32_t r = 0; r < rows; ++r) {
                const uint32_t pos = (bank * page + r) * 3U;
                const uint32_t source = ids.GetValue(pos);
                const uint32_t role = wire::Role(rank_, source);
                if ((role >= 2U) != remote) continue;
                const uint32_t key = L::Slot(role, ids.GetValue(pos + 1U), ids.GetValue(pos + 2U));
                if (issued - sent == slots) {
                    SendFrame(jobs[sent % slots], sent % slots);
                    ++sent;
                }
                jobs[issued % slots] = ((source & 7U) << 14U) | key;
                IssueCodec<false>(base + r, issued % slots);
                ++issued;
            }
        }
        for (; sent < issued; ++sent) SendFrame(jobs[sent % slots], sent % slots);
        ReleaseSlots();
    }

    __aicore__ inline void LoadDomainRoutes(uint32_t role, wire::Lane lane, uint32_t region)
    {
        lane_ = lane;
        activeBs_ = lengths_[role];
        routes_ = ub_[region];
        Fence<HardEvent::S_MTE2>();
        for (uint32_t j = 0; j < lane.count; ++j) {
            const uint32_t at = wire::FoldRow(capacity_, role, activeBs_, lane.token(j));
            DataCopyPad(routes_[64U * j], UbxTransport::Tensor(folds_ + at),
                        {1U, 40U, 0U, 0U, 0U}, {false, 0U, 0U, 0U});
        }
        Fence<HardEvent::MTE2_S>();
        p_->First(prof::route_arrive);
    }

    __aicore__ inline uint64_t DomainMask(uint32_t role)
    {
        uint64_t rows = 0;
        for (uint32_t j = 0; j < lane_.count; ++j)
            if (Mask(j, role) || (role == 2U && Mask(j, 3U))) rows |= 1ULL << j;
        return rows;
    }

    __aicore__ inline void RelayFrame(uint32_t role, uint32_t j)
    {
        const uint32_t mask = Mask(j, role);
        auto data = RunRaw(0U);
        uint32_t n;
        if (Single(mask)) {
            // Generation was checked by Choose. Forward the whole frame
            // including displaced bytes, with no conversion of the weight.
            const uint32_t k = __builtin_ctz(mask);
            n = LocalRows().GetValue((j & 7U) * 8U + k);
            const uint64_t offset = L::frames + uint64_t(L::Slot(role, lane_.token(j), k)) * L::frameStride;
            DataCopy(data, Payload(rank_, offset), n * 512U);
            Fence<HardEvent::MTE2_MTE3>();
        } else {
            Resume(role, j, mask);
            IssueSum(0U);
            const uint32_t packed = ConsumeSum<false>(0U, data);
            n = packed ? packed : rawFrames;
            data = RunPacket(0U);
            if constexpr (Profile) {
                if (GetBlockIdx() < groupCores) {
                    p_->Add(packed ? trace::half_packed : trace::half_raw);
                    p_->Add(trace::half_multi_bytes, n * 512U);
                } else p_->Add(trace::relay_bytes, (uint64_t(n * 512U) << 32U) | (packed ? 1U : 65536U));
            }
        }
        const uint64_t offset = L::pairHalf + uint64_t(HalfKey(role, j)) * L::frameStride;
        DataCopy(Gm(rank_ ^ 8U, offset), data, n * 512U);
        Fence<HardEvent::MTE3_S>();
        p_->Add(prof::clos_bytes, n * 512U);
        if constexpr (Profile) {
            if (GetBlockIdx() < groupCores) {
                p_->Add(prof::partial_tokens);
                p_->Add(trace::half_bytes, n * 512U);
            } else p_->Add(trace::relay_total, (uint64_t(n * 512U) << 32U) | 1U);
        }
        WaveEnd(prof::half_sent0, lane_.token(j) / 64U);
    }

    struct FlagRead {
        uint32_t role, row, bank, members, half;
    };
    static constexpr uint32_t flagPage = 1344U;
    static_assert(snapshotUb + 2U * flagPage <= 160U * 1024U);

    __aicore__ inline void LoadTags(LocalTensor<uint8_t> page, uint32_t k, uint64_t off)
    {
        auto source = Gm(rank_, off + 504U).template ReinterpretCast<uint64_t>();
        DataCopyPad<uint64_t, PaddingMode::Compact>(page[k * 160U].template ReinterpretCast<uint64_t>(),
            source, DataCopyExtParams{17U, 8U, 504U, 0U, 0U},
            DataCopyPadExtParams<uint64_t>{false, 0U, 0U, 0U});
    }

    // Preload only active K slots. A weighted peer-half subtotal uses
    // the first original slot belonging to that half.
    __aicore__ inline FlagRead IssueTags(const RouteSet& set, uint32_t role, uint32_t j, uint32_t bank)
    {
        auto page = ub_[snapshotUb + bank * flagPage];
        auto plan = ub_[role == 2U ? hostRoutesUb : halfRoutesUb].template ReinterpretCast<uint32_t>();
        const uint32_t masks = plan.GetValue(j * 16U + 8U);
        const uint32_t members = (masks >> (role * 8U)) & 255U;
        const uint32_t group = role == 2U ? masks >> 24U : 0U;
        const uint32_t half = group & (0U - group), t = set.lane.token(j);
        Fence<HardEvent::S_MTE2>();
        for (uint32_t left = members; left; left &= left - 1U) {
            const uint32_t k = __builtin_ctz(left);
            LoadTags(page, k, L::frames + uint64_t(L::Slot(role, t, k)) * L::frameStride);
        }
        if (half) LoadTags(page, __builtin_ctz(half), L::pairHalf + uint64_t(L::rows + t) * L::frameStride);
        SetFlag<HardEvent::MTE2_V>(5U + bank);
        return {role, j, bank, members, half};
    }

    __aicore__ inline bool ConsumeTags(const FlagRead& read)
    {
        const uint32_t j = read.row, role = read.role;
        const uint32_t first = j & ~7U, pos = j & 7U;
        StartWave(first, lane_.count, role);
        auto page = ub_[snapshotUb + read.bank * flagPage];
        const auto start = p_->Clock();
        WaitFlag<HardEvent::MTE2_V>(5U + read.bank);
        asc_vf_call<CheckSlotFlags>(dim3(256), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(page)),
                                    read.members | read.half, epoch_);
        Fence<HardEvent::V_S>();
        auto sizes = page.template ReinterpretCast<uint32_t>();
        for (uint32_t left=read.members;left;left &= left - 1U) {
            const uint32_t k = __builtin_ctz(left), n = sizes.GetValue(320U + k);
            if (!n) continue;
            LocalRows().SetValue(pos * 8U + k, n);
            directReady_ |= 1ULL << (pos * 8U + k);
        }
        if (read.half) {
            const uint32_t n = sizes.GetValue(320U + __builtin_ctz(read.half));
            if (n) {
                halfReady_ |= 1U << pos;
                HalfOffsets().SetValue(pos, HalfKey(role, j) * L::frameStride);
                halfPacked_ |= (n == rawFrames ? 0U : n) << (pos * 4U);
            }
        }
        p_->Elapsed(prof::member_poll_ticks, start);
        return TryPick(role, first, 1U << pos, true) != UINT32_MAX;
    }

    // Poll both independent token streams as one ring. Queue the next
    // metadata read before consuming the current one. A stalled last
    // token is reprobed only after its previous read has retired.
    __aicore__ inline void GatherDomains(RouteSet& owner, RouteSet& relay, uint32_t relayRole)
    {
        if (!(owner.work.todo | relay.work.todo)) return;
        bool other = relay.work.todo != 0;
        auto read = IssueTags(other ? relay : owner, other ? relayRole : 2U,
                              __builtin_ctzll(other ? relay.work.todo : owner.work.todo), 0U);
        for (;;) {
            auto& current = other ? relay : owner;
            auto& alternate = other ? owner : relay;
            const uint32_t j = read.row;
            const uint64_t rest = current.work.todo & ~(1ULL << j);
            const bool flip = alternate.work.todo != 0;
            const uint64_t candidates = flip ? alternate.work.todo : rest;
            FlagRead next{};
            if (candidates) {
                const bool nextOther = flip ? !other : other;
                const uint64_t later = candidates & (~0ULL << (j + (other && flip ? 0U : 1U)));
                next = IssueTags(nextOther ? relay : owner, nextOther ? relayRole : 2U,
                                 __builtin_ctzll(later ? later : candidates), read.bank ^ 1U);
            }
            SelectSet(current, other ? halfRoutesUb : hostRoutesUb);
            if (ConsumeTags(read)) {
                current.work.todo &= ~(1ULL << j);
                if (other) RelayFrame(relayRole, j);
                else {
                    if constexpr (Profile) { supplyBegin_ = p_->Clock(); returnWait_ = 0U; }
                    PostFramed(j);
                    WaveEnd(prof::subtotal_post0, lane_.token(j) / 64U);
                }
            }
            if (candidates) {
                read = next;
                if (flip) other = !other;
            } else if (current.work.todo) read = IssueTags(current, read.role, j, read.bank);
            else break;
        }
    }

    __aicore__ inline void RunDomains(uint32_t limit)
    {
        const uint32_t core = GetBlockIdx();
        scratch_ = ub_[retireUb];
        if (core < groupCores) {
            RouteSet host, mate;
            host.bs = lengths_[2];
            mate.bs = lengths_[3];
            host.lane = wire::StridedRows(host.bs, core, groupCores);
            mate.lane = wire::StridedRows(mate.bs, core, groupCores);
            LoadDomainRoutes(2U, host.lane, hostRoutesUb);
            host.work.todo = DomainMask(2U);
            LoadDomainRoutes(3U, mate.lane, halfRoutesUb);
            mate.work.todo = DomainMask(3U);
            p_->Mark(prof::partial_begin);
            GatherDomains(host, mate, 3U);
            p_->Mark(prof::partial_end);
        } else {
            const uint32_t sender = core - groupCores;
            const uint32_t rows = ExpertRows();
            if (rows > limit) { Trap(); return; }
            p_->Set(prof::total_rows, rows);
            p_->Mark(prof::push_begin);
            ScatterDomain(rows, sender, true);
            ScatterDomain(rows, sender, false);
            Fence<HardEvent::MTE3_S>();
            p_->Mark(prof::push_end);
            LoadDomainRoutes(1U, wire::PairRelayLane(lengths_[1], sender), halfRoutesUb);
            RouteSet empty, relay;
            relay.lane = lane_;
            relay.bs = activeBs_;
            relay.work.todo = DomainMask(1U);
            GatherDomains(empty, relay, 1U);
        }
        // Every core owns its final contiguous interval, including empty
        // intervals. No handoff counter or cross-core barrier is needed.
        const auto finalLane = wire::FinalLane(bs_, core);
        if (finalLane.count) {
            LoadDomainRoutes(0U, finalLane, halfRoutesUb);
            p_->Mark(prof::source_begin);
            uint32_t busy = 0U;
            for (uint32_t first = 0; first < finalLane.count; first += 8U) {
                OutputTile tile;
                BeginTile(tile, first, finalLane.count, 255U);
                while (tile.live) Progress(tile, 0U, busy, false);
            }
            for (; busy; busy &= busy - 1U) WaitFlag<HardEvent::MTE3_V>(__builtin_ctz(busy));
            p_->Mark(prof::output_done);
        }
#ifndef DEEPEP_EP32_SPLIT_RETIRE
        if (core < groupCores) Retire();
#endif
    }

public:
    __aicore__ inline void Run(const __gm__ UbxTransport::Args* args, GM_ADDR expert, GM_ADDR triples,
                              GM_ADDR counts, GM_ADDR weights, GM_ADDR ids, GM_ADDR output,
                              uint32_t bs, uint32_t limit, uint32_t magic, StageProfile<Profile>* profile,
                              GM_ADDR folds, uint32_t capacity)
    {
        args_ = args; p_ = profile; rank_ = args->rank; epoch_ = magic; bs_ = bs;
        expert_ = expert; triples_ = triples; counts_ = counts;
        weights_ = weights; ids_ = ids; output_ = output; folds_ = folds; capacity_ = capacity;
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
        const bool gather = core < lanes || (DirectTeam() && core < groupCores);
        p_->Set(prof::role, gather ? 0U : core < groupCores ? core / lanes : 4U);
        if constexpr (Profile) {
            initCycle_ = p_->Clock();
            p_->Set(prof::init_done, initCycle_);
        }
        if constexpr (h == 4096U && Experts == 640U) {
            if (DirectTeam() && capacity_ == 512U) {
                LoadLengths();
                if (planned_) {
                    domainRows_ = true;
                    RunDomains(limit);
                    return;
                }
            }
        }
        if (core < groupCores) LoadLengths();
        if (gather) Gather();
        else if (core < 3U * lanes) Relay(core < 2U * lanes ? 3U : 1U, ~0ULL);
        else if (core >= groupCores) {
            SendRows(limit);
            if ((DirectTeam() && core >= 5U * lanes) || bs_ > 64U) LoadLengths();
            if (DirectTeam() && core >= 5U * lanes)
                Relay(1U, wire::LocalRelayRows(core / lanes - 5U));
        }
        // On smaller devices the SQ workspace overlaps the fourth sum.
        // Otherwise overlap NIC completion with independent local folds.
        if (gather && !DirectTeam()) Retire();
        const uint32_t resident = DirectTeam() && bs_ > 32U ? 0U : 3U;
        Final(core / lanes == resident ? 0U : 1U);
        if (gather && DirectTeam()) Retire();
#if defined(DEEPEP_EP32_UDMA)
        if (drainPeer_ != UINT32_MAX) Drain(drainPeer_);
#endif
    }
};
}  // namespace UbxCombine::Ep32
