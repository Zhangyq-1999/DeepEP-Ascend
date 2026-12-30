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
__aicore__ inline constexpr uint64_t PackSlots(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                                              uint64_t e, uint64_t f, uint64_t g, uint64_t h)
{
    return a | (b << 8) | (c << 16) | (d << 24) | (e << 32) | (f << 40) | (g << 48) | (h << 56);
}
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
// No explicit RoCE Quiet on this transport. Keep the end field unused
// for the harness's existing queue-policy check.
inline constexpr auto first_relay_frame = prof::quiet_begin;
inline constexpr auto wave0_misses = prof::merged_returns;  // Gather, upper three 16-bit counts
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
        __ubuf__ uint32_t* jobs, uint32_t first, uint32_t count, uint32_t rank,
        __ubuf__ const uint32_t* solo, __ubuf__ uint32_t* direct)
{
    const uint32_t t = threadIdx.x;
    if (t < 8U) jobs[t] = 0U;
    if (!t && solo) direct[0] = 0U;
    asc_syncthreads();
    for (uint32_t i = t; i < count; i += 256U) {
        const uint32_t row = first + i;
        if (solo && (solo[wire::SoloWord(row)] & wire::SoloBit(row))) {
            direct[1U + asc_atomic_add(direct, 1U)] = i;
            continue;
        }
        asc_atomic_add(jobs + ((uint32_t(triples[3U * i]) - rank) & 7U), 1U);
    }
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
        const uint32_t row = first + i;
        if (solo && (solo[wire::SoloWord(row)] & wire::SoloBit(row))) continue;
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
        if (buckets != UINT32_MAX && (slot < 3U * 512U + 256U || !(buckets & (1U << (slot >> 9U))))) continue;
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

// A strip owns at most 64 physical rows. Its descriptor contains the
// page-relative first row and the number of valid entries, excluding pad.
__simt_vf__ __launch_bounds__(256) inline void ScatterJobs(__ubuf__ const int32_t* triples,
        __ubuf__ uint32_t* jobs, uint32_t rank, uint32_t phase,
        uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t strips)
{
    const uint32_t i = threadIdx.x;
    const uint32_t strip = (i & 128U) ? ((i & 64U) ? d : c) : ((i & 64U) ? b : a);
    const uint32_t n = strip & 255U, lane = i & 63U;
    const uint32_t offset = lane + ((n * phase) >> 3U);
    const uint32_t row = offset < n ? offset : offset - n;
    const uint32_t pos = ((i & ~63U) + row) * 3U;
    const uint32_t owner = lane < n ? uint32_t(triples[pos]) : rank;
    const uint32_t token = lane < n ? uint32_t(triples[pos + 1U]) : 0U;
    const uint32_t far = asc_ballot(((owner ^ rank) & 16U) != 0U);
    const uint32_t warp = i / 32U, bit = i & 31U;
    auto* masks = jobs + 256U;
    // Each warp writes one word per wave. The three ballots split the
    // remote set by source token without sorting or moving any payload.
    if (strips == 4U) {
        const uint32_t lo = asc_ballot((token & 64U) != 0U);
        const uint32_t mid = asc_ballot((token & 128U) != 0U);
        const uint32_t hi = asc_ballot((token & 256U) != 0U);
        if (bit < 8U)
            masks[bit * 8U + warp] = far & ((bit & 1U) ? lo : ~lo) &
                ((bit & 2U) ? mid : ~mid) & ((bit & 4U) ? hi : ~hi);
    } else if (!bit) {
        masks[warp] = far;
    }
    if (!bit) {
        const uint32_t left = n > lane ? n - lane : 0U;
        const uint32_t valid = left >= 32U ? ~0U : (1U << left) - 1U;
        masks[(strips == 4U ? 64U : 2U) + warp] = valid & ~far;
    }
    if (lane < n)
        jobs[i] = (((strip >> 8U) + row) << 17U) | ((owner & 7U) << 14U) |
                  (((rank ^ owner) >> 3U) << 12U) | (token << 3U) | uint32_t(triples[pos + 2U]);
}

// Each bit represents one real source row on this lane. Construct masks
// from the received route words without another pass over the K slots.
__simt_vf__ __launch_bounds__(64) inline void SelectRows(__ubuf__ const uint32_t* routes,
        __ubuf__ uint32_t* bits, uint32_t n, uint32_t wanted, bool skipSolo)
{
    const uint32_t i = threadIdx.x;
    const uint32_t slots = i < n ? routes[10U * i + 8U] : 0U;
    const uint32_t mask = asc_ballot((slots & wanted) && !(skipSolo && wire::SoloRow(slots)));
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
        uint32_t begin, uint32_t end, uint32_t role, uint32_t self, uint32_t epoch,
        __ubuf__ const uint32_t* relay)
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
    // A direct Gather owns up to two rows in this window. Check both
    // variable-length halves while the same warp decodes the member map.
    if (relay && i < 32U) {
        for (uint32_t r = begin; r < end; ++r) {
            if (!(routes[10U * r + 8U] >> 24U)) continue;
            const auto* f = relay + (r - begin) * WaveCodec::rawFrames * 8U;
            const uint32_t n = f[7] ^ ~epoch;
            const bool valid = (n >= WaveCodec::firstFrame && n < WaveCodec::firstFrame + 4U &&
                                n < WaveCodec::rawFrames) || n == WaveCodec::rawFrames;
            const uint32_t miss = asc_ballot(i < WaveCodec::rawFrames && i < n &&
                (f[i * 8U + 6U] != epoch || f[i * 8U + 7U] != f[7]));
            if (i == r && valid && !miss) {
                found = true;
                if (n != WaveCodec::rawFrames) packed = n << (4U * r);
            }
        }
    } else if (owner) {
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
    const bool legal = (n >= WaveCodec::firstFrame && n < WaveCodec::firstFrame + 4U &&
                        n < WaveCodec::rawFrames) || n == WaveCodec::rawFrames;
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

// The two input slots are separated by the maximum raw row size. Each
// warp restores just its own displaced words after both loads have issued.
__simt_vf__ __launch_bounds__(64) inline void RestorePair(__ubuf__ uint32_t* rows,
        __ubuf__ const uint32_t* tails, uint32_t first, uint32_t second)
{
    const uint32_t slot = threadIdx.x >> 5U, i = threadIdx.x & 31U;
    const uint32_t n = slot ? second : first;
    if (!n || i >= (n - 1U) * 2U) return;
    auto* row = rows + slot * (L::raw / 4U);
    // The seventeenth frame exceeds the 8 KiB slot. Its 128 displaced
    // bytes start at byte 376, so the aligned read covers bytes 352..511.
    const auto* saved = n == 17U ? tails + slot * 40U + 6U : row + n * 126U;
    row[(i >> 1U) * 128U + 126U + (i & 1U)] = saved[i];
}

constexpr uint32_t probeWords = WaveCodec::rawFrames * 8U;
__simt_vf__ __launch_bounds__(32) inline void ShortMask(__ubuf__ uint32_t* probes,
        __ubuf__ uint32_t* slots, uint32_t pending, uint32_t local, uint32_t epoch)
{
    const uint32_t lane = threadIdx.x;
    uint32_t available = 0U;
    while (pending) {
        const uint32_t k = __builtin_ctz(pending), bit = 1U << k;
        pending &= pending - 1U;
        auto* marker = probes + 9U * probeWords + k * 8U;
        const bool committed = k < 8U && marker[0] == epoch && marker[1] == ~epoch;
        const auto* block = probes + k * probeWords;
        const uint32_t n = block[7] ^ ~epoch;
        const bool legal = n == WaveCodec::rawFrames ||
            (n >= WaveCodec::firstFrame && n < WaveCodec::firstFrame + 4U && n < WaveCodec::rawFrames);
        const uint32_t miss = asc_ballot(legal && lane < n &&
            (block[8U * lane + 6U] != epoch || block[8U * lane + 7U] != block[7]));
        if (committed || (!(bit & local) && legal && !miss)) {
            available |= bit;
            if (!lane && k < 8U)
                slots[k] = (local & bit) ? marker[2] : (committed ? 0U : n);
            if (!lane && k == 8U) probes[9U * probeWords + 65U] = n;
        }
    }
    if (!lane) probes[9U * probeWords + 64U] = available;
}

// Roles relative to the source rank: 0=source, 1=other local half,
// 2=paired RoCE endpoint, 3=other remote half. K slots retain their identity.
template <uint32_t Experts, bool Profile, uint32_t UbBytes>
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
    bool planned_ = false, solo_ = false;
    uint32_t soloPeers_ = 0U;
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
        // A compressed half may be forwarded without re-encoding. Keep
        // eight spare bytes for its RoCE footer. Dense members already
        // reserve eight bytes per frame via WaveCodec::FrameLength.
        const uint32_t frames = (WaveCodec::body + misses + 8U + 511U) >> 9U;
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
        p_->Add(prof::expert_read_bytes, rawBytes);
        auto* count = reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr());
        if constexpr (Dense) {
            // Dense rows share one directory pass. Keeping epoch handling
            // there avoids a compiler-generated V-to-S wait per encoder call.
            WaveCodec::Encode<false>(Ptr(raw), Ptr(Packet(s)), count);
        } else {
            WaveCodec::Encode<true>(Ptr(raw), Ptr(Packet(s)), count, epoch_);
            SetFlag<HardEvent::V_S>(s + 1U);
        }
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
        // Start the existing source metadata DMA alongside the row count.
        DataCopy(status_[8U].template ReinterpretCast<uint8_t>(), UbxTransport::Tensor(folds_), wire::foldHeaderBytes);
        Fence<HardEvent::MTE2_S>();
        ReadLengths(8U);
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
    static constexpr uint32_t returnWorkUb = tableUb + 2U * L::raw;
    static_assert(returnWorkUb + 18U * 128U <= rxMaps);
    static_assert(tableUb + 66U * 128U <= rxMaps);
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
        const uint32_t frames = WaveCodec::FrameLength(WaveCodec::body + Format(s).GetValue(0));
        p_->Elapsed(prof::encode_ticks, start);
        if (frames == rawFrames)
            asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Raw(s))), rawFrames, epoch_);
        Fence<HardEvent::V_MTE3>();
        auto data = frames == rawFrames ? Raw(s) : Packet(s);
        const uint32_t bytes = frames * 512U;
        DataCopy(Gm(peer, L::frames + uint64_t(key) * L::frameStride), data, bytes);
        SetFlag<HardEvent::MTE3_MTE2>(s);
        storing_ |= 1U << s;
        CountLink(peer, bytes);
        p_->Add(frames == rawFrames ? prof::raw_members : prof::packed_members);
        p_->Add(prof::same_host_peer_mte_bytes, bytes);
        p_->Add(prof::members_pushed);
        WaveEnd(prof::member_seen0, (key >> 9U) & 7U);
    }
    // Separate from the triple table, index shard, codec and MTE ping-pong
    // buffers. Reuse the arena for reductions after the last SQ commit.
    static constexpr uint32_t soloMapUb = 114688U, soloListUb = L::shardStride;
    static_assert(soloMapUb + wire::SoloBytes(32U * L::slots * L::rows) <= formatUb);
    static_assert(soloListUb + (L::shardRows + 1U) * 4U <= 36864U);
    __aicore__ inline LocalTensor<uint32_t> SoloMap(uint32_t rows)
    {
        if (solo_) DataCopy(ub_[soloMapUb], UbxTransport::Tensor(folds_ + wire::FoldLane(capacity_, 4U, 0U)),
                            wire::SoloBytes(rows));
        return ub_[soloMapUb].template ReinterpretCast<uint32_t>();
    }
    // HNS 1825 ordered 512 B packets. The last two words carry the
    // generation and generation XOR frame count. For raw BF16 fill just
    // the unused tail with the generation (zero encoded frames).
    __aicore__ inline void AppendRawEpoch(LocalTensor<uint8_t> data, uint32_t bytes)
    {
        Duplicate(data[rawBytes].template ReinterpretCast<uint32_t>(), epoch_, (bytes - rawBytes) / 4U);
        Fence<HardEvent::V_MTE3>();
    }
    __aicore__ inline void SendSolo(uint32_t row, uint32_t peer, uint32_t t, uint32_t buffer)
    {
        const uint32_t id = (peer & 15U) * L::rows + t;
        constexpr uint32_t bytes = L::ReturnBytes(0U, h);
        auto* src = args_->peerMems[rank_] + bank_ + L::soloTx + uint64_t(id) * L::txStride;
        auto data = ub_[buffer];
        DataCopy(data, UbxTransport::Tensor(expert_ + uint64_t(row) * rawBytes), rawBytes);
        AppendRawEpoch(data, bytes);
        Fence<HardEvent::MTE2_MTE3>();
        DataCopy(UbxTransport::Tensor(src), data, bytes);
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + L::rx + L::ReturnOffset(t, bytes));
        // Order the GM row before SHMEM's same-core MTE3 SQ copy.
        PipeBarrier<PIPE_MTE3>();
        aclshmemx_roce_qp_put_nbi(dst, src, Ptr(ub_[formatUb]), bytes, peer, GetBlockIdx(), 7U);
        if constexpr (Profile) soloPeers_ |= 1U << peer;
        p_->First(prof::partial_send_first);
        p_->Last(prof::partial_send_last);
        if constexpr (Profile) p_->Add(prof::rdma_packets, (uint64_t(bytes) << 32U) | 1U);
        p_->Add(prof::expert_read_bytes, rawBytes);
    }
    __aicore__ inline void MteRows(uint32_t rows, uint32_t i, uint32_t senders)
    {
        const auto part = wire::Producer(rows, i, senders);
        if (part.begin == part.end) return;
        auto solo = SoloMap(rows);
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
                if (solo_ && (job & 8192U) && (solo.GetValue(wire::SoloWord(first + r)) & wire::SoloBit(first + r))) {
                    SendSolo(first + r, uint32_t(table.GetValue(3U * r)), (job >> 3U) & 511U, 86016U);
                    continue;
                }
                const uint32_t peer = (rank_ & ~7U) | (job >> 14U);
                // A local row only publishes its index. A short MTE row
                // carries readiness in the payload itself.
                if (h < 1024U || peer == rank_) {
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
        const bool ordered = wire::OrderedDense(group);
        auto current = IssuePair(group, base, word, queued, todo);
        while (current.size) {
            PipeBarrier<PIPE_V>();
            asc_vf_call<DescribeBatch>(dim3(current.size * 32U), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(Packet(base + 1U))),
                    reinterpret_cast<__ubuf__ uint32_t*>(Format(base).GetPhyAddr()),
                    reinterpret_cast<__ubuf__ uint32_t*>(Ptr(ub_[formatUb])), current.keys, current.size, epoch_, ordered);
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
        auto solo = SoloMap(rows);
        auto direct = ub_[soloListUb].template ReinterpretCast<uint32_t>();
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
                reinterpret_cast<__ubuf__ uint32_t*>(jobs.GetPhyAddr()), first, n, rank_,
                solo_ ? reinterpret_cast<__ubuf__ const uint32_t*>(solo.GetPhyAddr()) : nullptr,
                reinterpret_cast<__ubuf__ uint32_t*>(direct.GetPhyAddr()));
            const uint32_t bytes = ((n + 16U + 56U + 7U) & ~7U) * 4U;
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(rank_, at), ub_, bytes);
            Publish(rank_, at + shardStride - 32U, n);
            p_->Add(trace::shared_bytes, bytes);
            // All lanes can consume the ordinary jobs while the index
            // producers independently feed their cross-host queues.
            if (solo_) {
                const uint32_t count = direct.GetValue(0);
                for (uint32_t j = 1; j <= count; ++j) {
                    const uint32_t i = direct.GetValue(j);
                    SendSolo(first + i, table.GetValue(3U * i), table.GetValue(3U * i + 1U), 36864U);
                }
            }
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
            // Assisted rows already have an immutable map, including the
            // offsets of later runs. Launch it with a short first run. The
            // helper ticket covers the entire local image before this DB.
            if (wire::RemoteFrames(g) && DirectTeam() && packed.rows > 8U) {
                const uint32_t lead = 8U * WaveCodec::firstFrame * 512U;
                const uint64_t begin = p_->Clock();
                p_->First(trace::udma_first_submit);
                aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_RO>(
                    UbxTransport::RemoteAddress(args_, peer, bank_ + Rx(rank_, g)), local + Tx(peer, g),
                    Ptr(scratch_), lead, peer, Queue(), EVENT_ID5, aclshmemx_submit_t(state));
                pending = 0U;
                submitted = lead;
                p_->Elapsed(trace::udma_issue_ticks, begin);
                p_->Add(trace::udma_wqes);
                p_->Add(prof::udma_batches);
                p_->Add(trace::streamed_rows, 1ULL << 32U);
            }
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
        } else if (g < 3U) {
            // Start remote-half, paired and local-half traffic straight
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
        // Scatter has one per-wave series. Only record data feeding
        // cross-host Gather here. Local traffic used to overwrite it.
        if constexpr (Profile) if (!(g & 2U)) WaveEnd(prof::member_seen0, g >> 2U);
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
                // Groups 0..2 already send raw rows from expert GM. Include
                // the first 32 tokens in their batch instead of doing a
                // serial MTE put and marker for each one. Group 3 is encoded.
                if (h < 1024U || peer == rank_ || (g == 3U && w < 4U)) {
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
                SendGroup(peer, g, n, team && wire::Assisted(g));
                posted = true;
            }
            if constexpr (Profile)
                if (team && g == 3U && peer != rank_) p_->Mark(prof::half_sent7);
        }
        FlushDirect();
        ReleaseSlots();
        if (posted) FinishQueue(peer);
    }
#endif
    __aicore__ inline void SendRows(uint32_t rows, uint32_t limit, uint32_t active)
    {
        if (rows > limit) { Trap(); return; }
        p_->Set(prof::total_rows, rows);
        p_->Mark(prof::push_begin);
        const uint32_t core = GetBlockIdx();
#if defined(DEEPEP_EP32_UDMA)
        if (h >= 1024U && rows >= 2048U) {
            // A short source can still receive a skewed expert load.
            // Only the original SQ owners may enter the UDMA schedule.
            if (core < groupCores) return;
            const uint32_t i = core - groupCores;
            for (uint32_t task = i; task < 8U || task == i; task += GetBlockNum() - groupCores) Scatter(rows, task);
        } else
#endif
        if (rows) {
            const uint32_t i = active == UINT32_MAX ? core - groupCores : wire::ShortSender(core, active);
            const uint32_t senders = active == UINT32_MAX ? GetBlockNum() - groupCores :
                                      48U - __builtin_popcount(active);
            if (i >= rows) return;
            MteRows(rows, i, senders);
        }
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
        }
        Publish(rank_, RouteFlag(0), bs_);
        p_->Mark(trace::routed);
        Fence<HardEvent::MTE3_S>();
        if (n) {
            UbxTransport::Put(args_, peer, UbxTransport::RemoteAddress(args_, peer, bank_ + Routes(2)),
                              local + Routes(0), RouteBytes(n), scratch_);
            issued_ = 128U;
        }
        UbxTransport::Put(args_, peer, UbxTransport::RemoteAddress(args_, peer, bank_ + RouteFlag(2)),
                          local + RouteFlag(0), 32U, scratch_[issued_]);
        issued_ += 128U;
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
        ReadLengths(0U);
        p_->Elapsed(prof::route_wait_ticks, start);
    }
    __aicore__ inline void ReadLengths(uint32_t start)
    {
        planned_ = status_.GetValue(start) != 0U;
        solo_ = planned_ && DirectTeam() && (status_.GetValue(start + 1U) & wire::soloVersion);
        for (uint32_t role = 0; role < 4U; ++role) lengths_[role] = status_.GetValue(start + role * 8U) - 1U;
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
    uint32_t frames_ = 0U, prefixes_ = 0U, udmaPeers_ = 0U;
    uint32_t completeRows_ = 0U;
    static constexpr uint32_t snapshotUb = rxMaps + 512U;
    // Separate the relay's live snapshot and slot formats from the
    // owner's. The next role may start while the selected row is reduced.
    static constexpr uint32_t shortPage = 5376U;
    // Two independent 8 KiB pages reuse the retired scatter tile. A
    // short peer may coexist with a long one on an uneven replay.
    static constexpr uint32_t rolePage = 8192U, windowBytes = 3072U;
    static_assert(tableUb + 2U * rolePage <= returnWorkUb);
    static_assert(2U * rawFrames * 32U <= 1152U);
    static_assert(2U * windowBytes + 512U <= rolePage);
    static_assert(snapshotUb + windowBytes <= 162304U);
    bool secondPage_ = false, queuedWindow_ = false;
    uint32_t ahead_ = UINT32_MAX;
    __aicore__ inline uint32_t WindowBase(uint32_t role, bool second)
    {
        if (role == 3U && DirectTeam()) return tableUb + rolePage + second * windowBytes;
        return second ? tableUb : snapshotUb;
    }
    __aicore__ inline bool RowSnapshot(uint32_t t, uint32_t role, const wire::Lane& source)
    {
        return h < 1024U || (t < 32U && (!role || source.step));
    }
    __aicore__ inline void IssueWindow(uint32_t j, uint32_t role, const wire::Lane& source,
                                       LocalTensor<uint8_t> routes, bool second = false)
    {
        const uint32_t t = source.token(j), count = source.count - j < 8U ? source.count - j : 8U;
        auto snapshot = ub_[WindowBase(role, second)];
        auto* words = reinterpret_cast<__ubuf__ uint32_t*>(Ptr(snapshot));
        auto* slots = reinterpret_cast<__ubuf__ uint32_t*>(RowFormats(role, second).GetPhyAddr());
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
        // The first three groups are raw on all queue owners.
        if (L::Group(role, t) >= 3U)
            DataCopy(snapshot[256U], Gm(rank_, base + mapOffset + ((t >> 3U) & 7U) * 32U), peers);
        DataCopy(snapshot[512U + lo * 256U], Gm(rank_, L::memberFlag + L::Slot(role, t + lo, 0U) * 32U),
                 (hi - lo) * 256U);
        __ubuf__ uint32_t* relay = nullptr;
        if (role == 2U && paired && !source.step) {
            auto marks = ub_[tableUb + 4096U + second * 1152U];
            relay = reinterpret_cast<__ubuf__ uint32_t*>(Ptr(marks));
            auto plan = routes.template ReinterpretCast<uint32_t>();
            for (uint32_t i = lo; i < hi; ++i)
                if (plan.GetValue(10U * (j + i) + 8U) >> 24U)
                    DataCopy(marks[(i - lo) * rawFrames * 32U], Gm(rank_, L::RelayFrame(t + i) + 480U),
                             DataCopyParams{uint16_t(rawFrames), 1U, 15U, 0U});
        } else if (!(role & 1U)) {
            const uint32_t key = (role >> 1U) * L::rows + source.index(j + lo);
            DataCopy(snapshot[2560U + lo * 32U], Gm(rank_, L::halfFlag + key * 32U), (hi - lo) * 32U);
        }
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<DecodeWindow>(dim3(64), words,
            reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(routes[j * 40U])), slots,
            reinterpret_cast<__ubuf__ uint32_t*>(HalfOffsets().GetPhyAddr()), lo, hi, role, rank_ & 7U, epoch_, relay);
    }
    __aicore__ inline void StartWave(uint32_t j, uint32_t n, uint32_t role, bool second = false, bool decoded = false)
    {
        if (!queuedWindow_ && activeRole_ == role && wave_ == j / 8U) return;
        secondPage_ = second;
        activeRole_ = role;
        wave_ = j / 8U;
        loaded_ = encoded_ = halfReady_ = halfPacked_ = completeRows_ = 0U;
        frames_ = prefixes_ = 0U;
        directReady_ = 0U;
        // A short worker needs only the K slots of its own token.
        // ShortPoll includes the half and all still missing inputs.
        if (planned_ && DirectTeam() && lane_.step) return;
        const uint64_t begin = p_->Clock();
        if (!queuedWindow_) IssueWindow(j, role, lane_, routes_);
        if (!second && !decoded) Fence<HardEvent::V_S>();
        auto snapshot = ub_[WindowBase(role, second)];
        auto result = snapshot.template ReinterpretCast<uint32_t>();
        if (RowSnapshot(lane_.token(j), role, lane_)) {
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(256U);
        } else {
            directReady_ = snapshot.template ReinterpretCast<uint64_t>().GetValue(352U);
            const uint32_t halves = result.GetValue(706U);
            udmaPeers_ |= halves >> 16U;
            halfReady_ = halves & 255U;
            if constexpr (Profile) if (role == 2U && halfReady_ && FramedRelay(role))
                p_->First(trace::first_relay_frame);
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
        const uint32_t peers = routes_.template ReinterpretCast<uint32_t>().GetValue(j * 10U + 9U);
        return (peers >> (k * 3U)) & 7U;
    }
    __aicore__ inline LocalTensor<uint32_t> RowFormats(uint32_t role, bool second)
    {
        const uint32_t table = role == 3U && DirectTeam() ?
            tableUb + rolePage + 2U * windowBytes + second * 256U :
            (second ? tableUb + windowBytes : formatUb + 512U);
        return ub_[table].template ReinterpretCast<uint32_t>();
    }
    __aicore__ inline LocalTensor<uint32_t> LocalRows() { return RowFormats(activeRole_, secondPage_); }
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
    __aicore__ __attribute__((noinline)) bool SlotReady(uint32_t role, uint32_t j, uint32_t k)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k), bit = 1U << p, i = (j & 7U) * 8U + k;
        if (directReady_ & (1ULL << i)) return true;
        if (h < 1024U || p == (rank_ & 7U) || t < 32U) {
            // Sender row counts can differ. A queue producer covers its
            // whole raw group with one SO. A smaller producer still uses
            // the per-row tag, including its lossless format and fallback.
            const bool batch = h >= 1024U && role && p != (rank_ & 7U);
            uint32_t format = 0U;
            if (!batch || !(loaded_ & bit)) {
                // For a remote half W0 is either a raw UDMA bucket or an
                // in-band MTE row. Neither publishes an individual flag.
                if (!batch && Probe(L::memberFlag + slot * 32U, prof::member_poll_ticks)) {
                    format = status_.GetValue(2);
                } else {
                    if (!batch || !Probe(RxTag(p, L::Group(role, t)) + signalOffset, prof::member_poll_ticks)) {
                        if (h < 1024U || p == (rank_ & 7U) || (udmaPeers_ & bit)) return false;
                        return FrameReady(L::frames + uint64_t(slot) * L::frameStride, i);
                    }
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
                const bool rolling = group >= 3U && !wire::OrderedDense(group);
                if (rolling && ReadMap(p, tag, word, false)) encoded_ |= bit;
                else if (!(prefixes_ & bit)) {
                    if (rolling && !(wire::RemoteFrames(group) && DirectTeam()) &&
                        ReadMap(p, tag, word, true)) prefixes_ |= bit;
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
                p_->Add(GetBlockIdx() >= groupCores ? prof::first_wqe : trace::prefix_used,
                        (role >= 2U && GetBlockIdx() < groupCores) ? (1ULL << 48U) | 1U : 1U);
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
    __aicore__ inline bool ShortRows()
    {
        return h >= 1024U && planned_ && DirectTeam() && lane_.step;
    }
    // Short workers only need their own row. Issue the pending member,
    // half and RoCE footer reads together and consume one readiness mask.
    static_assert((9U * probeWords + 80U) * 4U <= shortPage && tableUb + 2U * shortPage + 256U <= returnWorkUb);
    static constexpr uint32_t footer = (9U * probeWords + 72U) * 4U;
    uint32_t pendingProbe_ = 0U;
    __aicore__ __attribute__((noinline)) uint32_t IssueShort(uint32_t role, uint32_t j, uint32_t missing,
                       bool remote, const wire::Lane& source, LocalTensor<uint8_t> plan)
    {
        const uint32_t t = source.token(j);
        auto page = ub_[tableUb + (role & 1U) * rolePage];
        const uint32_t peers = plan.template ReinterpretCast<uint32_t>().GetValue(j * 10U + 9U);
        const DataCopyParams strip{uint16_t(rawFrames), 1U, 15U, 0U};
        uint32_t local = 0U;
        Fence<HardEvent::S_MTE2>();
        if (remote)
            DataCopy(page[footer], Gm(rank_, L::rx + L::ReturnOffset(source.ReturnSlot(j), 32U)), 32U);
        for (uint32_t bits = missing & 255U; bits; bits &= bits - 1U) {
            const uint32_t k = __builtin_ctz(bits), slot = L::Slot(role, t, k);
            const uint32_t peer = (peers >> (k * 3U)) & 7U;
            const bool self = peer == (rank_ & 7U);
            if (self) local |= 1U << k;
            else {
                const uint64_t at = L::frames + uint64_t(slot) * L::frameStride;
                DataCopy(page[k * probeWords * 4U], Gm(rank_, at + 480U), strip);
            }
            const uint64_t flag = self || !role ? L::memberFlag + slot * 32U :
                                                 RxTag(peer, L::Group(role, t)) + signalOffset;
            DataCopy(page[(9U * probeWords + 8U * k) * 4U], Gm(rank_, flag), 32U);
        }
        if (missing & 256U) {
            const uint64_t at = L::HalfFrame(role, t);
            DataCopy(page[8U * probeWords * 4U], Gm(rank_, at + 480U), strip);
        }
        SetFlag<HardEvent::MTE2_V>(6U);
        return missing | (local << 16U);
    }
    __aicore__ __attribute__((noinline)) uint32_t ShortPoll(uint32_t role, uint32_t j, uint32_t mask, bool half, bool remote)
    {
        const uint32_t shift = j * 8U;
        const uint32_t need = (mask & ~uint32_t(directReady_ >> shift)) |
            ((half && !(halfReady_ & (1U << j))) ? 256U : 0U);
        if (!need) return 0U;
        const uint64_t start = p_->Clock();
        if constexpr (Profile) if (bs_ <= 32U) {
            p_->Add(prof::final_end1);
            p_->Add(prof::final_end2, __builtin_popcount(need));
            p_->First(prof::final_end3);
            if (pendingProbe_) p_->Add(prof::final_end7);
        }
        const uint32_t query = pendingProbe_ ? pendingProbe_ : IssueShort(role, j, need, remote, lane_, routes_);
        pendingProbe_ = 0U;
        const uint32_t missing = query & 511U, local = query >> 16U;
        auto page = ub_[tableUb + (role & 1U) * rolePage];
        WaitFlag<HardEvent::MTE2_V>(6U);
        asc_vf_call<ShortMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(page)),
            reinterpret_cast<__ubuf__ uint32_t*>(LocalRows().GetPhyAddr()) + shift, missing, local, epoch_);
        Fence<HardEvent::V_S>();
        auto words = page.template ReinterpretCast<uint32_t>();
        const uint32_t ready = words.GetValue(9U * probeWords + 64U);
        directReady_ |= uint64_t(ready & 255U) << shift;
        halfReady_ |= ((ready >> 8U) & 1U) << j;
        if (ready & 256U) {
            const uint32_t n = words.GetValue(9U * probeWords + 65U);
            if (n != rawFrames) halfPacked_ |= n << (4U * j);
        }
        if constexpr (Profile) if (bs_ <= 32U && role == 2U && (ready & 256U)) p_->First(prof::final_end5);
        p_->Elapsed(prof::member_poll_ticks, start);
        if (!remote || words.GetValue(footer / 4U + 6U) != epoch_) return 0U;
        return wire::RunField(j, (words.GetValue(footer / 4U + 7U) ^ epoch_) & 15U);
    }
    __aicore__ inline bool HalfReady(uint32_t role, uint32_t j)
    {
        const uint32_t bit = 1U << (j & 7U);
        if (halfReady_ & bit) return true;
        if (ShortRows()) return false;  // poll the whole pending mask on the next iteration
        if (FramedRelay(role)) {
            auto probe = ub_[flagScratch];
            const uint64_t start = p_->Clock();
            DataCopy(probe, Gm(rank_, L::RelayFrame(lane_.token(j)) + 480U),
                     DataCopyParams{uint16_t(rawFrames), 1U, 15U, 0U});
            Fence<HardEvent::MTE2_V>();
            asc_vf_call<FrameMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(probe)), epoch_);
            Fence<HardEvent::V_S>();
            const uint32_t n = probe.template ReinterpretCast<uint32_t>().GetValue(0);
            p_->Elapsed(prof::half_wait_ticks, start);
            if (!n) return false;
            halfReady_ |= bit;
            p_->First(trace::first_relay_frame);
            if (n != rawFrames) halfPacked_ |= n << (4U * (j & 7U));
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
            // One failed probe has one blocking input. A missing member
            // wins until the owner's complete K prefix has arrived.
            if constexpr (Profile) {
                if (!first && role >= 2U && DirectTeam())
                    p_->Add(trace::wave0_misses, 1ULL << (role == 3U ? 16U : prefix != mask ? 32U : 48U));
            }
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
    __aicore__ inline void ReadFramed(LocalTensor<uint8_t> out, uint64_t at, uint32_t n)
    {
        const bool overflow = n * 512U > L::raw;
        DataCopy(out, Payload(rank_, at), overflow ? L::raw : n * 512U);
        auto last = overflow ? ub_[flagScratch] : out[(n - 1U) * 512U];
        if (overflow) DataCopy(last, Payload(rank_, at + L::raw), 512U);
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<UnstampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(out)),
                                    reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(last)), n);
        Fence<HardEvent::V_MTE2>();
    }
    // Eight distinct trailer slots live past the RoCE descriptor scratch.
    // ReduceHalf retires all of them with its existing V -> MTE2 event.
    static constexpr uint32_t tailsUb = returnWorkUb + 18U * 128U, tailBytes = 160U;
    static_assert(tailsUb + 8U * tailBytes <= rxMaps);
    static constexpr uint32_t forwardSlot = UINT32_MAX - 1U;
    // The low byte is the reducer format. The upper byte carries the
    // original frame count until both MTE2 loads have been issued.
    __aicore__ inline uint32_t FetchFrames(LocalTensor<uint8_t> out, uint64_t at, uint32_t n, uint32_t slot)
    {
        const uint32_t format = n == rawFrames ? 0U : n;
        if (slot == UINT32_MAX) {
            ReadFramed(out, at, n);
            return format;
        }
        // A single-member relay keeps its header. Its output slot has
        // room for all 17 frames, unlike the 8 KiB reduction input.
        if (n == 17U && slot != forwardSlot) {
            DataCopy(out, Payload(rank_, at), L::raw);
            DataCopy(ub_[tailsUb + slot * tailBytes], Payload(rank_, at + L::raw + 352U), tailBytes);
        } else DataCopy(out, Payload(rank_, at), n * 512U);
        return (n << 8U) | format;
    }
    __aicore__ inline void RestoreInputs(LocalTensor<uint8_t> x, uint32_t pair, uint32_t a, uint32_t b)
    {
        Fence<HardEvent::MTE2_V>();
        if (!((a | b) >> 8U)) return;
        asc_vf_call<RestorePair>(dim3(64), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(x)),
            reinterpret_cast<__ubuf__ const uint32_t*>(Ptr(ub_[tailsUb + pair * 2U * tailBytes])),
            a >> 8U, b >> 8U);
        PipeBarrier<PIPE_V>();
    }
    __aicore__ __attribute__((noinline)) uint32_t LoadMember(uint32_t role, uint32_t j, uint32_t k,
        LocalTensor<uint8_t> out, uint32_t input = UINT32_MAX)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k);
        const uint32_t i = (j & 7U) * 8U + k;
        // PickShort, TryPick, the completed-row bitmap or Advance
        // has already resolved the producer and the matching format.
        const uint32_t info = LocalRows().GetValue(i);
        uint32_t packed = 0U;
        if (h < 1024U || p == (rank_ & 7U) || t < 32U) {
            const uint32_t offset = lane_.part * width_ * 2U;
            if (p == (rank_ & 7U)) {
                DataCopy(out, UbxTransport::Tensor(expert_ + uint64_t(info - firstLocal) * rawBytes + offset), width_ * 2U);
                p_->Add(prof::local_mte_bytes, width_ * 2U);
            } else if (h >= 1024U && info) {
                packed = FetchFrames(out, L::frames + uint64_t(slot) * L::frameStride, info, input);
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
                packed = FetchFrames(out, at, n, input);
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
    template <bool First>
    __aicore__ inline void FinishTwo(LocalTensor<uint8_t> x, LocalTensor<uint8_t> y, bool pa, bool pb,
                                      float wa, float wb, __ubuf__ uint16_t* out)
    {
        if (pa && pb) WaveCodec::FinishPair<true, true, First>(Ptr(x), Ptr(y), Accum(), wa, wb, out);
        else if (pa) WaveCodec::FinishPair<true, false, First>(Ptr(x), Ptr(y), Accum(), wa, wb, out);
        else if (pb) WaveCodec::FinishPair<false, true, First>(Ptr(x), Ptr(y), Accum(), wa, wb, out);
        else WaveCodec::FinishPair<false, false, First>(Ptr(x), Ptr(y), Accum(), wa, wb, out);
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
    template <bool Emit = false>
    __aicore__ __attribute__((noinline)) void ReduceHalf(uint32_t role, uint32_t row, uint32_t mask, bool first = true,
                                      uint32_t other = 0U, uint32_t pos = 2U)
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
            const uint32_t slot = pair * 2U;
            const uint32_t fa = ka == 8U ? LoadHalf(role, row, x, slot) : LoadMember(role, row, ka, x, slot);
            const bool pa = (fa & 255U) != 0U;
            const float wa = ka == 8U ? Contribution(row, other) : Weight(row, ka);
            if (mask) {
                const uint32_t kb = __builtin_ctz(mask);
                mask &= mask - 1U;
                const uint32_t fb = kb == 8U ? LoadHalf(role, row, y, slot + 1U) :
                                              LoadMember(role, row, kb, y, slot + 1U);
                const bool pb = (fb & 255U) != 0U;
                const float wb = kb == 8U ? Contribution(row, other) : Weight(row, kb);
                RestoreInputs(x, pair, fa, fb);
                if (Emit && !mask && pos < 2U) {
                    auto* out = reinterpret_cast<__ubuf__ uint16_t*>(Ptr(RunRaw(pos)));
                    if (first && !pair) FinishTwo<true>(x, y, pa, pb, wa, wb, out);
                    else FinishTwo<false>(x, y, pa, pb, wa, wb, out);
                } else if (first && !pair) Pair<true>(x, y, pa, pb, wa, wb);
                else Pair<false>(x, y, pa, pb, wa, wb);
            } else {
                RestoreInputs(x, pair, fa, 0U);
                if (Emit && pos < 2U) {
                    auto* out = reinterpret_cast<__ubuf__ uint16_t*>(Ptr(RunRaw(pos)));
                    if (first && !pair) WaveCodec::FinishRow<true>(Ptr(x), Accum(), wa, pa, out);
                    else WaveCodec::FinishRow<false>(Ptr(x), Accum(), wa, pa, out);
                } else Fold(x, first && !pair, pa, wa);
            }
            ++pair;
            if (mask) PipeBarrier<PIPE_V>();  // preserve the FP32 sum dependency
        }
        Fence<HardEvent::V_MTE2>();
    }
    __aicore__ inline void Resume(uint32_t role, uint32_t j, uint32_t mask, uint32_t pos, uint32_t other = 0U)
    {
        const bool held = Saved(role, j);
        sum_ = ub_[held ? 81920U : 34816U].template ReinterpretCast<float>();
        const uint32_t left = mask & ~(held ? heldMask_ : 0U);
        ReduceHalf<true>(role, j, left, !held, other, pos);
        // Slot 2 aliases an input. Only disjoint full rows can round from
        // registers, and a completed prefix has no remaining VF to fuse.
        if (pos >= 2U || width_ != h || !(left | other)) {
            PipeBarrier<PIPE_V>();
            Cast(RunRaw(pos).template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
        }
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
    // StageRow fences the footer writer before its single payload copy.
    // Only the half return needs its own vector-to-store event here.
    template<bool Roce>
    __aicore__ inline uint32_t IssueSum(uint32_t pos, bool startRaw = false)
    {
        auto data = RunRaw(pos);
        if (h < 1024U || startRaw) {
            if constexpr (!Roce) Fence<HardEvent::V_MTE3>();
            return 0U;
        }
        PipeBarrier<PIPE_V>();
        WaveCodec::Encode<false>(Ptr(data), Ptr(RunPacket(pos)),
                                reinterpret_cast<__ubuf__ uint32_t*>(Format(pos).GetPhyAddr()));
        SetFlag<HardEvent::V_S>(pos + 4U);
        if constexpr (!Roce) SetFlag<HardEvent::V_MTE3>(pos + 4U);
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
        if constexpr (!Roce) WaitFlag<HardEvent::V_MTE3>(pos + 4U);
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
        Resume(role, j, mask, pos);
        return IssueSum<false>(pos, activeBs_ <= 32U || (role == 3U && activeBs_ >= 256U && j < 8U));
    }
    uint32_t halfFormat_ = 0U, halfTag_ = 0U;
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
    // Long cross-host relay slots are separate from the local half and
    // the two short sources. A token alone identifies its destination.
    __aicore__ inline bool FramedRelay(uint32_t role)
    {
        return role >= 2U && h >= 1024U && DirectTeam() && !lane_.step;
    }
    __aicore__ __attribute__((noinline)) void RelayRow(uint32_t role, uint32_t j, uint32_t slot)
    {
        const uint32_t mask = Mask(j, role);
        auto row = RunRaw(slot);
        uint32_t count = rawFrames;
        bool forward = false;
        if (Single(mask)) {
            const uint32_t n = LoadMember(role, j, __builtin_ctz(mask), row, forwardSlot);
            forward = (n >> 8U) != 0U;
            if (forward) {
                count = n >> 8U;
                Fence<HardEvent::MTE2_MTE3>();
            } else {
                if (n) count = n;
                Fence<HardEvent::MTE2_V>();
            }
        } else {
            Resume(role, j, mask, slot);
            PipeBarrier<PIPE_V>();
            WaveCodec::Encode<true>(Ptr(row), Ptr(RunPacket(slot)),
                reinterpret_cast<__ubuf__ uint32_t*>(Format(slot).GetPhyAddr()), epoch_);
            const uint64_t start = p_->Clock();
            Fence<HardEvent::V_S>();
            count = WaveCodec::FrameLength(WaveCodec::body + Format(slot).GetValue(0));
            p_->Elapsed(prof::encode_ticks, start);
            if (count != rawFrames) row = RunPacket(slot);
        }
        if (!forward) {
            if (Single(mask) || count == rawFrames)
                asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(Ptr(row)), count, epoch_);
            Fence<HardEvent::V_MTE3>();
        }
        const uint32_t bytes = count * 512U;
        const auto at = lane_.step ? L::HalfFrame(role, lane_.token(j)) : L::RelayFrame(lane_.token(j));
        DataCopy(Gm(rank_ ^ 8U, at), row, bytes);
        if constexpr (Profile) {
            // A relay core owns at most one pair per wave. Slot zero
            // starts that pair, so the high byte identifies paired waves.
            const uint64_t waveBit = slot ? 0ULL : 1ULL << (56U + j / 8U);
            if (GetBlockIdx() >= groupCores) {
                if (!Single(mask)) p_->Add(trace::relay_bytes, (uint64_t(bytes) << 32U) |
                    (count == rawFrames ? 65536U : 1U));
                p_->Add(trace::relay_total, (uint64_t(bytes) << 32U) | 1U);
                p_->Add(prof::clos_bytes, bytes);
                WaveEnd(prof::half_sent0, j / 8U);
                return;
            }
            if (lane_.step) {
                if (forward) p_->Add(prof::final_end6);
            } else p_->Add(trace::frame_rows, (1ULL << 48U) | waveBit);
            if (!Single(mask)) {
                p_->Add(count == rawFrames ? trace::half_raw : trace::half_packed);
                p_->Add(trace::half_multi_bytes, bytes);
            }
            p_->Add(prof::partial_tokens);
            p_->Add(trace::half_bytes, bytes);
            p_->Add(prof::clos_bytes, bytes);
            WaveEnd(prof::half_sent0, j / 8U);
        }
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
        uint32_t first = 0U;
        bool second = false;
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
            reinterpret_cast<__ubuf__ uint32_t*>(out.GetPhyAddr()), n, wanted,
            solo_ && role >= 2U && activeBs_ >= wire::soloMin);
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
    __aicore__ inline bool PickShort(uint32_t role, uint32_t j)
    {
        const uint32_t mask = Mask(j, role) & ~(Saved(role, j) ? heldMask_ : 0U);
        const bool half = role == 2U && Mask(j, 3U);
        ShortPoll(role, j, mask, half, false);
        const uint32_t ready = wire::ReadyPrefix(mask, uint32_t(directReady_ >> (j * 8U)));
        if (ready == mask && (!half || (halfReady_ & (1U << j)))) {
            if constexpr (Profile) if (bs_ <= 32U && role == 2U) p_->First(prof::final_end4);
            return true;
        }
        if (ready && (!heldMask_ || Saved(role, j))) {
            sum_ = ub_[81920U].template ReinterpretCast<float>();
            const bool fresh = !heldMask_;
            heldRow_ = role * 64U + j;
            heldMask_ |= ready;
            ReduceHalf(role, j, ready, fresh);
            if (GetBlockIdx() < groupCores) p_->Add(trace::incremental);
        }
        return false;
    }
    __aicore__ inline uint32_t Choose(Pending& work, uint32_t role)
    {
        if (ShortRows()) {
            StartWave(0U, lane_.count, role);
            for (uint32_t bits = uint32_t(work.todo); bits; bits &= bits - 1U) {
                const uint32_t j = __builtin_ctz(bits);
                if (PickShort(role, j)) return j;
            }
            return UINT32_MAX;
        }
        const uint32_t first = work.Next();
        const bool refresh = activeRole_ != role || wave_ != first / 8U;
        const bool usedPrefetch = queuedWindow_;
        StartWave(first, lane_.count, role);
        uint32_t pending = work.Rows(first);
        const uint32_t ahead = ahead_;
        ahead_ = UINT32_MAX;
        if (pending & completeRows_) {
            if constexpr (Profile) {
                if (role >= 2U && usedPrefetch) p_->Add(trace::incremental, 1ULL << 48U);
            }
            return first + uint32_t(__builtin_ctz(pending & completeRows_));
        }
        // The V->S event for page zero also covers the lookahead issued
        // behind it. Consume a *complete* younger token on an older miss,
        // then resume the oldest pending window without changing K order.
        if (ahead != UINT32_MAX) {
            auto words = ub_[WindowBase(role, true)].template ReinterpretCast<uint32_t>();
            const uint32_t ready = work.Rows(ahead) & (words.GetValue(708U) | (words.GetValue(709U) << 4U)) &
                                   ~(words.GetValue(706U) >> 8U);
            if (ready) {
                queuedWindow_ = true;
                StartWave(ahead, lane_.count, role, true);
                if constexpr (Profile) p_->Add(trace::prefix_used, 1ULL << 32U);
                return ahead + uint32_t(__builtin_ctz(ready));
            }
        }
        return ProbePending(work, role, first, pending, refresh || usedPrefetch);
    }
    __aicore__ inline uint32_t ProbePending(Pending& work, uint32_t role, uint32_t first,
                                           uint32_t pending, bool freshPage)
    {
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
        const uint32_t group = L::Group(role, token);
        const bool cached = freshPage && h >= 1024U && udmaPeers_ == 255U &&
                            (group < 3U || (token >= 32U && wire::OrderedDense(group)));
        const uint32_t j = TryPick(role, first, pending, cached);
        if (j == UINT32_MAX) work.Miss(first);
        return j;
    }
    // An outstanding read always belongs to the next nonempty role.
    // Its pending set cannot change until the next Choose on this core.
    __aicore__ inline void PrefetchOther(RouteSet& next, uint32_t role)
    {
        if (!next.work.todo || !DirectTeam()) return;
        auto plan = ub_[role == 2U ? hostRoutesUb : halfRoutesUb];
        if (planned_ && next.lane.step) {
            if (h < 1024U) return;
            const uint32_t j = __builtin_ctzll(next.work.todo);
            const uint32_t word = plan.template ReinterpretCast<uint32_t>().GetValue(j * 10U + 8U);
            const uint32_t mask = ((word >> (8U * role)) & 255U) & ~(Saved(role, j) ? heldMask_ : 0U);
            const uint32_t need = mask | ((role == 2U && (word >> 24U)) ? 256U : 0U);
            if (need) pendingProbe_ = IssueShort(role, j, need, false, next.lane, plan);
            return;
        }
        const uint32_t first = next.work.Next();
        IssueWindow(first, role, next.lane, plan);
        const uint64_t more = next.work.todo & ~wire::LaneWave(first >> 3U);
        if (more && !next.lane.step && h >= 1024U) {
            ahead_ = uint32_t(__builtin_ctzll(more)) & ~7U;
            IssueWindow(ahead_, role, next.lane, plan, true);
            if constexpr (Profile) p_->Add(trace::prefix_used, 1ULL << 16U);
        }
        queuedWindow_ = true;
        if constexpr (Profile) p_->Add(trace::incremental, 1ULL << (role == 2U ? 16U : 32U));
    }
    // Slots have independent DMA lifetimes. Retire an old write only
    // when its slot is needed again, or before leaving this role.
    uint32_t halfLive_ = 0U;
    __aicore__ inline void AcquireOutput(uint32_t slot)
    {
        if (!(halfLive_ & (1U << slot))) return;
        WaitFlag<HardEvent::MTE3_S>(slot + 2U);
        halfLive_ &= ~(1U << slot);
    }
    __aicore__ inline void ReleaseHalf()
    {
        AcquireOutput(0U);
        AcquireOutput(1U);
    }
    __aicore__ inline void SendFramed(uint32_t role, uint32_t j, uint32_t slot)
    {
        AcquireOutput(slot);
        RelayRow(role, j, slot);
        SetFlag<HardEvent::MTE3_S>(slot + 2U);
        halfLive_ |= 1U << slot;
    }
    __aicore__ inline void SendHalf(uint32_t role, Pending& work, uint32_t j, bool& posted)
    {
        if (ShortRows()) {
            SendFramed(role, j, 1U);
            work.Finish(0U, 1U << j);
            return;
        }
        if (FramedRelay(role)) {
            SendFramed(role, j, 1U);
            work.Finish(j & ~7U, 1U << (j & 7U));
            return;
        }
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
        bytes += StoreHalf(role, r - 1U, rows - 1U, offset + bytes, queue, previous);
        if (!queue) SetFlag<HardEvent::MTE3_S>(2U);
        work.Finish(first, ((1U << rows) - 1U) << (j & 7U));
        const uint32_t marks = rows * 32U;
        // Two 128 B banks in the unused upper half of tag_. The previous
        // payload fence retired the older bank. Prepare this notification
        // during the payload store and publish only after its completion.
        auto tags = tag_[64U + halfTag_];
        halfTag_ ^= 32U;
        uint32_t at = offset;
        for (uint32_t i = 0; i < rows; ++i) {
            const uint32_t frames = (halfFormat_ >> (4U * i)) & 15U;
            auto mark = tags[i * 8U];
            mark.SetValue(0, epoch_);
            mark.SetValue(1, ~epoch_);
            mark.SetValue(2, frames);
            mark.SetValue(3, at);
            at += frames ? frames * 512U : width_ * 2U;
        }
        if (!queue) {
            const uint64_t start = p_->Clock();
            WaitFlag<HardEvent::MTE3_S>(2U);
            p_->Elapsed(trace::stage_fence_ticks, start);
        }
        Fence<HardEvent::S_MTE3>();
        if (!queue)
            DataCopy(Gm(rank_ ^ 8U, L::halfFlag + key * 32U), tags.template ReinterpretCast<uint8_t>(), marks);
#if defined(DEEPEP_EP32_UDMA)
        else {
            DataCopy(Gm(rank_, L::halfTxFlag + key * 32U), tags.template ReinterpretCast<uint8_t>(), marks);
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
    __aicore__ __attribute__((noinline)) uint32_t LoadHalf(uint32_t role, uint32_t j, LocalTensor<uint8_t> out,
                                                               uint32_t input = UINT32_MAX)
    {
        const uint32_t packed = (halfPacked_ >> (4U * (j & 7U))) & 15U;

        if (role || GetBlockIdx() >= groupCores) WaveEnd(prof::half_seen0, j / 8U);
        else if constexpr (Profile) {
            // Keep the remote and final local half reads separate.
            if (j / 8U == 7U) p_->Mark(trace::final_half);
        }
        if (ShortRows())
            return FetchFrames(out, L::HalfFrame(role, lane_.token(j)), packed ? packed : rawFrames, input);
        if (FramedRelay(role)) {
            const uint64_t slot = L::RelayFrame(lane_.token(j));
            return FetchFrames(out, slot, packed ? packed : rawFrames, input);
        }
        const uint32_t offset = HalfOffsets().GetValue(j & 7U);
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
    __aicore__ inline uint32_t PrepareReturn(uint32_t j, uint32_t pos)
    {
        const uint32_t own = Mask(j, 2U), other = Mask(j, 3U);
        if (!own || (!other && Single(own))) {
            // Preserve the existing format and avoid re-encoding a forwarded row.
            auto data = RunRaw(pos);
            const uint32_t frames = own ? LoadMember(2U, j, __builtin_ctz(own), data) : LoadHalf(2U, j, data);
            if (frames) Fence<HardEvent::MTE2_S>();
            else Fence<HardEvent::MTE2_MTE3>();
            return frames;
        }
        Resume(2U, j, own, pos, other);
        return IssueSum<true>(pos);
    }
    // Banked TX rows stay immutable across the next launch. The receiver
    // consumes the footer, and the HNS backend recovers SQ credits on demand.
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
        // A dynamically indexed constant table costs a DCCI + DSB per
        // post on A5. Keep eight field indices in each scalar immediate.
        constexpr uint64_t first = trace::PackSlots(
            prof::direct_begin, prof::direct_end, prof::direct_ready_first, prof::direct_ready_last,
            prof::member_clear_ticks, prof::same_host_rdma_bytes, prof::fm_bytes, prof::udma_batches);
        constexpr uint64_t second = trace::PackSlots(
            prof::udma_rows, prof::udma_quiets, prof::udma_quiet_ticks, prof::fm_first,
            prof::fm_last, prof::clos_first, prof::clos_last, prof::udma_bytes);
        const uint32_t run = traceRun_++;
        const uint64_t fields = run < 8U ? first : second;
        const auto field = static_cast<prof::Field>((fields >> (8U * (run & 7U))) & 255U);
        const uint64_t value = Quanta(post - initCycle_, 17U) | (uint64_t(bytes / 32U) << 17U) |
            (Quanta(issue - supplyBegin_, 13U) << 27U) | (Quanta(returnWait_, 11U) << 40U) |
            (Quanta(post - issue, 11U) << 51U) | (uint64_t(rows) << 62U);
        p_->Set(field, value);
    }
    // One immutable TX reservation and one in-band completion per token.
    __aicore__ inline uint32_t StageReturn(uint32_t off, uint32_t packed)
    {
        constexpr uint32_t pos = 0U;
        auto data = RunRaw(pos);
        if (packed == UINT32_MAX) packed = ConsumeSum<true>(pos, data);
        const uint32_t last = L::ReturnBytes(packed, h);
        if (packed) {
            auto tail = data[last - 32U].template ReinterpretCast<uint32_t>();
            tail.SetValue(6U, epoch_);
            tail.SetValue(7U, epoch_ ^ packed);
            Fence<HardEvent::S_MTE3>();
        } else {
            AppendRawEpoch(data, last);
        }
        DataCopy(Payload(rank_, L::tx + off), data, last);
        p_->Add(packed ? prof::packed_returns : prof::raw_returns);
        return last;
    }
    template <bool Framed = false>
    __aicore__ __attribute__((noinline)) void PostReturn(uint32_t slot, uint32_t bytes, uint64_t source)
    {
        const uint32_t off = Framed ? slot * L::returnStride : L::ReturnOffset(slot, bytes);
        const uint32_t peer = rank_ ^ 16U;
        auto* src = args_->peerMems[rank_] + bank_ + source;
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + L::rx + off);
        auto* work = Ptr(scratch_[issued_]);
        issued_ += 128U;
        const uint64_t begin = p_->Clock();
        // HNS 1825, SHMEM b41a8fa5. The public PUT builds its WQE in
        // independent UB, copies it to the SQ with MTE3, then waits for
        // MTE3 before ringing the doorbell. Order the two transfers on
        // that pipe without stalling Scalar before WQE construction.
        PipeBarrier<PIPE_MTE3>();
        aclshmemx_roce_qp_put_nbi(dst, src, work, bytes, peer, GetBlockIdx(), 7U);
        p_->Elapsed(trace::udma_issue_ticks, begin);
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes);
        p_->Add(prof::rdma_packets);
        if constexpr (Profile) {
            const uint64_t now = p_->Clock();
            if (lastPost_ && now - lastPost_ > maxGap_) maxGap_ = now - lastPost_;
            lastPost_ = now;
            if (DirectTeam()) TracePost(begin, now, bytes, 1U);
            p_->Set(trace::post_gap, maxGap_);
            p_->Add(trace::returns_bytes, bytes);
            p_->Add(trace::return_runs);
            p_->First(prof::partial_send_first);
            p_->Last(prof::partial_send_last);
        }
    }
    __aicore__ inline bool DirectTeam() { return GetBlockNum() == 56U; }
    __aicore__ inline void ReturnReady(uint32_t j)
    {
        const uint32_t first = j & ~7U;
        if constexpr (Profile) {
            if (planned_ && DirectTeam())
                p_->Add(prof::push_end, uint64_t(1U + (first >> 3U)) << (traceRun_ * 4U));
            supplyBegin_ = p_->Clock();
            returnWait_ = 0U;
        }
        AcquireOutput(0U);
        const uint32_t format = PrepareReturn(j, 0U);
        const uint32_t slot = lane_.ReturnSlot(j);
        const uint32_t bytes = StageReturn(slot * L::txStride, format);
        PostReturn(slot, bytes, L::tx + uint64_t(slot) * L::txStride);
        WaveEnd(prof::subtotal_post0, first / 8U);
    }

    // With a single role and row the lane can consume its fold directly.
    // There is no sibling to pair with and no candidate window to rotate.
    __aicore__ inline void SingleGather(uint32_t role, uint32_t team)
    {
        const uint32_t n = ReadRoutes(role), j = wire::ReturnStart(n, team);
        p_->Mark(prof::partial_begin);
        if (Mask(j, role) || (role == 2U && Mask(j, 3U))) {
            StartWave(0U, n, role);
            while (!PickShort(role, j)) {}
            if (role == 3U) {
                SendFramed(role, j, 1U);
                ReleaseHalf();
            } else ReturnReady(j);
        }
        p_->Mark(prof::partial_end);
    }
    // Each role keeps one request in flight. Probe the inactive page
    // before touching the selected row. Its decoder cannot overwrite the
    // live row formats or the other role's half-frame snapshot.
    __aicore__ inline void QueueWindow(RouteSet& set, uint32_t role)
    {
        if (!set.work.todo) return;
        set.first = set.work.Next();
        set.second = !set.second;
        IssueWindow(set.first, role, set.lane, ub_[role == 3U ? halfRoutesUb : hostRoutesUb], set.second);
        SetFlag<HardEvent::V_S>(role);
        if constexpr (Profile) p_->Add(trace::incremental, 1ULL << (role == 2U ? 16U : 32U));
    }
    __aicore__ inline uint32_t TakeWindow(RouteSet& set, uint32_t role)
    {
        const uint64_t start = p_->Clock();
        WaitFlag<HardEvent::V_S>(role);
        p_->Elapsed(prof::member_poll_ticks, start);
        auto marks = ub_[WindowBase(role, set.second)].template ReinterpretCast<uint32_t>();
        const uint32_t done = marks.GetValue(708U) | (marks.GetValue(709U) << 4U);
        return done & set.work.Rows(set.first) & ~(marks.GetValue(706U) >> 8U);
    }
    // Each team owns at most two adjacent rows per wave. Drain only
    // ready rows. Partial K prefixes keep their own FP32 accumulator.
    __aicore__ inline void StreamGather(RouteSet& host, RouteSet& relay)
    {
        bool wantRelay = true;
        QueueWindow(relay, 3U);
        QueueWindow(host, 2U);
        while (host.work.todo || relay.work.todo) {
            bool other = !host.work.todo || (relay.work.todo && wantRelay);
            uint32_t ready = other ? TakeWindow(relay, 3U) : TakeWindow(host, 2U);
            // A ready page never waits for its sibling. Refresh an empty
            // page while consuming the sibling, even on consecutive hits.
            if (!ready && host.work.todo && relay.work.todo) {
                if (other) QueueWindow(relay, 3U);
                else QueueWindow(host, 2U);
                other = !other;
                ready = other ? TakeWindow(relay, 3U) : TakeWindow(host, 2U);
                if constexpr (Profile) p_->Add(trace::prefix_used,
                    (1ULL << 16U) | (uint64_t(ready != 0U) << 32U));
            }
            const uint32_t role = other ? 3U : 2U;
            auto& set = other ? relay : host;
            SelectSet(set, other ? halfRoutesUb : hostRoutesUb);
            queuedWindow_ = true;
            const uint32_t first = set.first;
            StartWave(first, lane_.count, role, set.second, true);
            // Both empty: alternate which role gets the prefix probe.
            wantRelay = ready ? !other : !wantRelay;
            if (!ready) {
                const uint32_t j = ProbePending(set.work, role, first, set.work.Rows(first), true);
                if (j != UINT32_MAX) ready = 1U << (j & 7U);
            } else if constexpr (Profile) p_->Add(trace::incremental, 1ULL << 48U);
            if (ready) set.work.Finish(first, ready);
            QueueWindow(set, role);
            for (; ready; ready &= ready - 1U) {
                const uint32_t j = first + uint32_t(__builtin_ctz(ready));
                if (other) SendFramed(role, j, (ready & (ready - 1U)) ? 0U : 1U);
                else ReturnReady(j);
            }
        }
    }
    // No ticket exchange or second scan of produced results. The worker
    // holding a completed subtotal also owns the RDMA SQ and row buffer.
    __aicore__ inline void Gather(bool compact)
    {
        const uint32_t team = GetBlockIdx() / lanes;
        const bool parallel = DirectTeam();
        scratch_ = ub_[parallel ? returnWorkUb : tableUb];
        routes_ = ub_[hostRoutesUb];
        if (!team) {
            if (!planned_) PublishRoutes();
            else if (bs_ > 64U) Publish(rank_, RouteFlag(0U), 0U);
        }
        bool ownerWork = true, relayWork = parallel;
        uint32_t relayTeam = team;
        if (planned_ && parallel) {
            const uint32_t a = Source(lengths_[2]).count, b = Source(lengths_[3]).count;
            relayTeam = compact ? wire::ShortRelayTeam(lengths_[2], lengths_[3], team) :
                                  wire::RelayTeam(lengths_[3], team);
            ownerWork = wire::ReturnStart(a, team) < a;
            relayWork = wire::ReturnStart(b, relayTeam) < b;
            if (!ownerWork && !relayWork) return;
            if (h >= 1024U && ownerWork != relayWork && lengths_[ownerWork ? 2U : 3U] <= 32U) {
                SingleGather(ownerWork ? 2U : 3U, ownerWork ? team : relayTeam);
                return;
            }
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
        host.work.todo = ActiveRows(2U, n) & (parallel ? wire::ReturnRows(n, team) : ~0ULL);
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
        if (parallel && planned_ && h >= 1024U &&
            (!host.work.todo || !host.lane.step) && (!relay.work.todo || !relay.lane.step)) {
            StreamGather(host, relay);
            ReleaseHalf();
            p_->Mark(prof::partial_end);
            return;
        }
        bool posted = false, preferRelay = true;
        while (host.work.todo || relay.work.todo) {
            for (uint32_t attempt = 0; attempt < 2U; ++attempt) {
                const bool other = preferRelay != (attempt != 0U);
                auto& set = other ? relay : host;
                if (!set.work.todo) continue;
                SelectSet(set, other ? halfRoutesUb : hostRoutesUb);
                // Isolate the repeated gap between the third and fourth
                // posts. These two profile slots are unused on Gather.
                const bool track = Profile && traceRun_ == 3U;
                const uint64_t begin = track ? p_->Clock() : 0U;
                const uint32_t j = Choose(set.work, other ? 3U : 2U);
                if (track) p_->Elapsed(prof::partial_plan_done, begin);
                // A successful pick switches roles. A miss tries the
                // sibling next. Both cases can read that page immediately.
                if (other) PrefetchOther(host, 2U);
                else PrefetchOther(relay, 3U);
                if (j == UINT32_MAX) continue;
                if (other) {
                    const uint64_t send = track ? p_->Clock() : 0U;
                    SendHalf(3U, set.work, j, posted);
                    if (track) p_->Elapsed(prof::source_end, send);
                } else {
                    set.work.Finish(j & ~7U, 1U << (j & 7U));
                    ReturnReady(j);
                }
                preferRelay = !other;
                break;
            }
        }
        ReleaseHalf();
        p_->Mark(prof::partial_end);
    }
    // The local relay is independent of the inter-host SUM. Compressors
    // retire their own UB slots before taking on this part of the scatter.
    __aicore__ inline void Relay(uint32_t role, uint64_t mask)
    {
        routes_ = ub_[halfRoutesUb];
        scratch_ = ub_[tableUb];
        const uint32_t n = ReadRoutes(role);
        if (ShortRows() && n <= 2U) {
            const uint32_t j = __builtin_ctzll(mask);
            if (j < n && Mask(j, role)) {
                StartWave(0U, n, role);
                while (!PickShort(role, j)) {}
                SendFramed(role, j, 1U);
                ReleaseHalf();
            }
            return;
        }
        Pending work{ActiveRows(role, n) & mask};
        bool posted = false;
        while (work.todo) {
            const uint32_t j = Choose(work, role);
            if (j != UINT32_MAX) SendHalf(role, work, j, posted);
        }
#if defined(DEEPEP_EP32_UDMA)
        if (posted) FinishQueue(rank_ ^ 8U);
#endif
        if (halfLive_) ReleaseHalf();
        else Fence<HardEvent::MTE3_S>();
    }

    // The schedule assigns a fixed payload slot to every return.
    struct Returns {
        uint32_t formats = 0U, predecessors = 0U;
    };
    __aicore__ inline void ObserveRuns(Returns& runs, uint32_t first, uint32_t count, uint32_t base)
    {
        const uint64_t start = p_->Clock();
        auto record = ub_[flagScratch].template ReinterpretCast<uint32_t>();
        Fence<HardEvent::S_MTE2>();
        // In-order delivery inside one WRITE is required here. Never
        // infer the visibility of any other token or another QP.
        const uint32_t at = L::ReturnOffset(lane_.ReturnSlot(first + base), 32U);
        DataCopy(ub_[flagScratch], Gm(rank_, L::rx + at),
                 DataCopyParams{uint16_t(count), 1U, uint16_t(L::returnStride / 32U - 1U), 0U});
        Fence<HardEvent::MTE2_S>();
        for (uint32_t word = 0; word < count; ++word) {
            const uint32_t i = base + word;
            if (wire::RunFormat(runs.formats, i)) continue;
            if (record.GetValue(word * 8U + 6U) != epoch_) continue;
            const uint32_t code = record.GetValue(word * 8U + 7U) ^ epoch_;
            runs.formats |= wire::RunField(i, code & 15U);
            if (code >> 4U) {
                // Only odd slots can terminate an adjacent pair.
                const uint32_t prev = i ^ 1U;
                runs.formats |= wire::RunField(prev, code >> 4U);
                runs.predecessors |= 1U << prev;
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
    // Prefer a ready row or a cached first K slot. Unassigned tokens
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
    template <bool Short = false>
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
            const uint32_t ready = Short ?
                wire::ReadyPrefix(row.remaining, uint32_t(directReady_ >> (j * 8U))) : Prefix(0U, j, row.remaining);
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
            const uint32_t off = L::ReadOffset(lane_.ReturnSlot(j), i, runs.formats, runs.predecessors, h);
            DataCopy(a_, Payload(rank_, L::rx + off),
                     wire::RowBytes(format, width_));
        }
        if (remote || lastHalf) Fence<HardEvent::MTE2_V>();
        if (busy & (1U << (slot & 1U))) WaitFlag<HardEvent::MTE3_V>(slot & 1U);
        auto* out = reinterpret_cast<__ubuf__ uint16_t*>(Ptr(result));
        if (pair) {
            const float wa = Contribution(j, other), wb = Contribution(j, remote);
            FinishTwo<false>(b_, a_, halfPacked, format != 1U, wa, wb, out);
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
        t.runs.formats = t.runs.predecessors = 0U;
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
        if (t.refresh) {
            const bool single = planned_ && DirectTeam() && lane_.step;
            ObserveRuns(t.runs, t.first, single ? 1U : t.count, single ? t.work[0].j : 0U);
        }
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
    __aicore__ inline void SingleOutput(uint32_t j)
    {
        StartWave(0U, lane_.count, 0U);
        Work row;
        Start(row, j);
        Returns runs;
        auto out = ub_[55296U];
        const bool remote = Mask(j, 2U) | Mask(j, 3U);
        for (;;) {
            const bool need = remote && !runs.formats;
            if ((row.remaining & ~uint32_t(directReady_ >> (j * 8U))) ||
                (row.other && !(halfReady_ & (1U << j)))) {
                if (const uint32_t field = ShortPoll(0U, j, row.remaining, row.other != 0U, need)) {
                    runs.formats = field;
                    WaveEnd(prof::subtotal_seen0, 0U);
                    p_->First(prof::remote_ready_first);
                    p_->Last(prof::remote_ready_last);
                }
            } else if (need) ObserveRuns(runs, 0U, 1U, j);
            if (Advance<true>(row, 0U, runs, 0U, out)) break;
        }
        Fence<HardEvent::V_MTE3>();
        DataCopy(UbxTransport::Tensor(output_ + lane_.index(j) * rawBytes), out, rawBytes);
        WaveEnd(prof::final_end0, 0U);
        p_->First(prof::final_first_token);
        p_->Last(prof::final_last_token);
        p_->Add(prof::final_tokens);
        Fence<HardEvent::MTE3_S>();
        p_->Mark(prof::output_done);
    }
    __aicore__ inline void Final(uint32_t worker, bool compact)
    {
        const bool single = planned_ && DirectTeam() && lengths_[0] <= 32U;
        const uint32_t row = wire::OutputRow(GetBlockIdx() / lanes, compact);
        if (single) {
            if (row >= Source(lengths_[0]).count) return;
            worker = 0U;
        } else if (worker && bs_ <= 64U) return;
        routes_ = ub_[halfRoutesUb];
        const uint32_t n = ReadRoutes(0U);
        if (!n || (worker && n <= 8U)) return;
        if (ShortRows()) {
            p_->Mark(prof::source_begin);
            SingleOutput(row);
            return;
        }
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
        constexpr uint32_t residentRows = (returnWorkUb - tableUb) / (sizeof(float) * h) + 3U;
        if (single) {
            BeginTile(tiles[0], 0U, n, 1U << row);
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
                const uint32_t start = wire::OutputStart(job);
                if (start >= n) {
                    exhausted = true;
                    w ^= 1U;
                    continue;
                }
                BeginTile(tile, start & ~7U, n, wire::OutputMask(start));
                live |= 1U << w;
            } else StartWave(tile.first, n, 0U);
            const bool ahead = Profile && live == 3U && tiles[w ^ 1U].first < tile.first;
            const bool progress = Progress(tile, w, busy, ahead);
            if (!tile.live) {
#if defined(DEEPEP_EP32_UDMA)
                // Give each local relay one output tile to cover its last
                // PUT. Earlier scatter senders retire midway through Final.
                if (drainPeer_ != UINT32_MAX && !exhausted &&
                    (GetBlockIdx() >= 5U * lanes || 2U * (tile.first + 8U) >= n)) {
                    Drain(drainPeer_);
                    drainPeer_ = UINT32_MAX;
                }
#endif
                live &= ~(1U << w);
                if (live) w ^= 1U;
            } else if (!progress && (!exhausted || live == 3U)) w ^= 1U;
        }
        for (; busy; busy &= busy - 1U) WaitFlag<HardEvent::MTE3_V>(uint32_t(__builtin_ctz(busy)));
        p_->Mark(prof::output_done);
    }

    // The frame experiment uses one representation for scatter, both
    // subtotals, local loopback and RoCE. All addresses use source tokens.
    static constexpr uint32_t packetPitch = 10368U;
    static_assert(WaveCodec::body + WaveCodec::Row::width + 512U + 32U <= packetPitch);
    static constexpr uint32_t probeBase = 60416U, pagePitch = 2688U;
    // Scatter pages are retired before the first local FP32 accumulator.
    // The two working sets share the upper arena, keeping the per-QP
    // control area and all live input/output frames disjoint.
    static constexpr uint32_t planBase = 65792U, planSpan = 2048U;
    static constexpr uint32_t pendingBase = 69888U, sqBase = 70144U;
    static constexpr uint32_t statusBase = 72192U, sumBase = 73728U;
    static constexpr uint32_t sumBytes = 4U * h;
    static constexpr uint32_t arenaBytes = UbBytes < 240U * 1024U ? UbBytes : 240U * 1024U;
    static constexpr uint32_t kept = (arenaBytes - sumBase) / sumBytes;
    static_assert(kept >= 2U && pendingBase + 32U * 4U <= sqBase && statusBase + 256U <= sumBase);
    static constexpr uint32_t halfBit = 256U, peerBit = 512U;
    static constexpr uint64_t partialBase = L::member;
    static_assert(partialBase + 2ULL * L::rows * L::frameStride <= L::memberFlag);
    static_assert(probeBase + 2U * pagePitch <= planBase && planBase + planSpan * 2 <= pendingBase);
    static constexpr uint32_t listMax = 32U;
    static_assert(listMax * 64U <= planSpan && planBase + 2U * planSpan <= pendingBase);
    static_assert(5U * packetPitch + rawBytes <= probeBase && 16U * 128U <= statusBase - sqBase);
    uint32_t outputTurn_ = 0U, outputLive_ = 0U, readTurn_ = 0U, readLive_ = 0U;
    __aicore__ inline LocalTensor<uint8_t> WireSlot(uint32_t slot) { return ub_[slot * packetPitch]; }
    __aicore__ inline uint32_t WireLength(uint32_t s)
    {
        const uint64_t at = p_->Clock();
        WaitFlag<HardEvent::V_S>(s + 1U);
        const uint32_t n = Format(s).GetValue(0);
        if constexpr (Profile) {
            const uint64_t elapsed = p_->Clock() - at;
            p_->Add(prof::encode_ticks, elapsed);
            returnWait_ = elapsed;
        }
        return n;
    }
    __aicore__ inline void WireEncode(LocalTensor<uint8_t> src, LocalTensor<uint8_t> packet, uint32_t s)
    {
        WaveCodec::Encode<true, true>(Ptr(src), Ptr(packet),
            reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr()), epoch_);
        SetFlag<HardEvent::V_S>(s + 1U);
        SetFlag<HardEvent::V_MTE3>(s + 1U);
    }
    template <bool Raw>
    __aicore__ inline void SendWireRow(uint32_t job, uint32_t s)
    {
        const uint32_t peer = (rank_ & ~7U) | (job >> 14U);
        const uint32_t bytes = 512U * (Raw ? rawFrames : WireLength(s));
        WaitFlag<HardEvent::V_MTE3>(s + 1U);
        DataCopy(Gm(peer, L::frames + uint64_t(job & 16383U) * L::frameStride), WireSlot(s), bytes);
        if constexpr (Raw) SetFlag<HardEvent::MTE3_MTE2>(s);
        else SetFlag<HardEvent::MTE3_V>(s);
        if constexpr (Profile) {
            if (peer != rank_) CountLink(peer, bytes);
            else p_->Add(trace::local_rows);
            p_->Add(bytes == 512U * rawFrames ? prof::raw_members : prof::packed_members);
            p_->Add(prof::members_pushed);
            if (job & 8192U) p_->Last(prof::source_end);
            else p_->First(prof::partial_plan_done);
            WaveEnd(prof::member_seen0, (job >> 9U) & 7U);
        }
    }
    static constexpr uint32_t tileRows = 64U;
    static constexpr uint32_t pageRows = 4U * tileRows;
    static constexpr uint32_t workBase = sumBase + 2U * pageRows * 12U;
    static_assert(workBase + (pageRows + 9U * 8U) * 4U <= arenaBytes);

    __aicore__ inline void ReadSlice(uint32_t start, uint32_t n, uint32_t segment)
    {
        DataCopyPad(ub_[sumBase + segment * tileRows * 12U], UbxTransport::Tensor(triples_ + 12U * start),
                    DataCopyExtParams{1U, n * 12U, 0U, 0U, 0U},
                    DataCopyPadExtParams<uint8_t>{false, 0U, 0U, 0U});
    }
    struct Page {
        uint32_t strip[4];
        uint32_t count;
    };
    __aicore__ inline void ReadPage(Page& p, uint32_t start, uint32_t n, uint32_t worker,
                                   uint32_t team, uint32_t page)
    {
        p.count = n > team * tileRows ? 4U : 1U;
        for (uint32_t j = 0U; j < p.count; ++j) {
            const auto span = wire::ScatterStrip(n, worker, team, j, p.count);
            const uint32_t rows = span.end - span.begin;
            p.strip[j] = (span.begin << 8U) | rows;
            if (rows) ReadSlice(start + span.begin, rows, page * 4U + j);
        }
    }
    template <bool Raw>
    __aicore__ inline void EncodeNext(LocalTensor<uint32_t> targets, uint32_t& encoded, uint32_t& sent)
    {
        const uint32_t s = encoded % slots;
        if constexpr (Raw) {
            WaitFlag<HardEvent::MTE2_V>(s);
            WaveCodec::StampRaw(Ptr(WireSlot(s)), epoch_);
            SetFlag<HardEvent::V_MTE3>(s + 1U);
            SendWireRow<true>(targets.GetValue(s), s);
            ++encoded;
            ++sent;
        } else {
            if (encoded >= slots) WaitFlag<HardEvent::MTE3_V>(s);
            WaitFlag<HardEvent::MTE2_V>(s);
            WireEncode(WireSlot(slots + s), WireSlot(s), s);
            SetFlag<HardEvent::V_MTE2>(s);
            ++encoded;
            if (encoded - sent >= 2U) {
                SendWireRow<false>(targets.GetValue(sent % slots), sent % slots);
                ++sent;
            }
        }
    }
    __aicore__ inline uint32_t RowTarget(LocalTensor<int32_t> rows, uint32_t i, uint32_t src)
    {
        return ((src & 7U) << 14U) |
            L::Slot(wire::Role(rank_, src), rows.GetValue(3U * i + 1U), rows.GetValue(3U * i + 2U));
    }
    template <bool Raw>
    __aicore__ inline void SendOneRow(uint32_t row)
    {
        // The input address is known before the route arrives. Queue both
        // reads and start the codec before resolving the target on Scalar.
        ReadSlice(row, 1U, 0U);
        SetFlag<HardEvent::MTE2_S>(0U);
        p_->First(prof::expert_first_read);
        DataCopy(WireSlot(Raw ? 0U : slots), UbxTransport::Tensor(expert_ + uint64_t(row) * rawBytes), rawBytes);
        Fence<HardEvent::MTE2_V>();
        if constexpr (Raw) {
            WaveCodec::StampRaw(Ptr(WireSlot(0U)), epoch_);
            SetFlag<HardEvent::V_MTE3>(1U);
        } else WireEncode(WireSlot(slots), WireSlot(0U), 0U);
        WaitFlag<HardEvent::MTE2_S>(0U);
        auto table = ub_[sumBase].template ReinterpretCast<int32_t>();
        SendWireRow<Raw>(RowTarget(table, 0U, table.GetValue(0U)), 0U);
        if constexpr (Raw) WaitFlag<HardEvent::MTE3_MTE2>(0U);
        else WaitFlag<HardEvent::MTE3_V>(0U);
        p_->Set(prof::total_rows, 1U);
        if constexpr (!Raw) p_->Set(trace::encoder_rows, 1U);
        p_->Mark(prof::push_end);
    }
    template <bool Raw>
    __aicore__ inline void WireScatter(uint32_t rows, uint32_t worker, uint32_t team)
    {
        const auto first = wire::Producer(rows, worker, team);
        if (first.begin == first.end) return;
        p_->Mark(prof::push_begin);
        if (first.end == first.begin + 1U) {
            SendOneRow<Raw>(first.begin);
            return;
        }
        const uint32_t span = team * pageRows;
        Page page{};
        ReadPage(page, 0U, rows < span ? rows : span, worker, team, 0U);
        auto jobs = ub_[workBase].template ReinterpretCast<uint32_t>();
        auto masks = jobs[pageRows].template ReinterpretCast<uint64_t>();
        auto targets = status_[32U];
        uint32_t launched = 0U, packed = 0U, sent = 0U;
        for (uint32_t start = 0U, bank = 0U; start < rows; start += span, bank ^= 1U) {
            auto table = ub_[sumBase + bank * pageRows * 12U].template ReinterpretCast<int32_t>();
            const uint32_t strips = page.count;
            // The encoder can have an input in flight on any of events 0..2.
            UbxTransport::Sync<HardEvent::MTE2_V>(slots);
            asc_vf_call<ScatterJobs>(dim3(tileRows * strips), reinterpret_cast<__ubuf__ const int32_t*>(table.GetPhyAddr()),
                reinterpret_cast<__ubuf__ uint32_t*>(jobs.GetPhyAddr()), rank_, (worker + rank_) & 7U,
                page.strip[0], page.strip[1], page.strip[2], page.strip[3], strips);
            if (start + span < rows) {
                const uint32_t next = rows - start - span;
                ReadPage(page, start + span, next < span ? next : span, worker, team, bank ^ 1U);
            }
            Fence<HardEvent::V_S>();
            // One 64-bit word per strip. Waves only select issue order.
            // The input, codec and send slots stay live across boundaries.
            const uint32_t words = strips == 4U ? 9U * 4U : 2U;
            for (uint32_t w = 0U; w < words; ++w) {
                const uint32_t firstJob = (w & (strips - 1U)) * tileRows;
                for (uint64_t bits = masks.GetValue(w); bits; bits &= bits - 1U) {
                    const uint32_t entry = jobs.GetValue(firstJob + __builtin_ctzll(bits));
                    const uint32_t row = entry >> 17U, job = entry & 0x1ffffU;
                    const uint32_t s = launched % slots;
                    if (launched >= slots) {
                        if constexpr (Raw) WaitFlag<HardEvent::MTE3_MTE2>(s);
                        else WaitFlag<HardEvent::V_MTE2>(s);
                    }
                    p_->First(prof::expert_first_read);
                    DataCopy(WireSlot(Raw ? s : slots + s), UbxTransport::Tensor(expert_ + uint64_t(start + row) * rawBytes), rawBytes);
                    SetFlag<HardEvent::MTE2_V>(s);
                    targets.SetValue(s, job);
                    ++launched;
                    if (launched - packed >= 2U) EncodeNext<Raw>(targets, packed, sent);
                }
            }
        }
        if (launched != packed) EncodeNext<Raw>(targets, packed, sent);
        if constexpr (!Raw) {
            if (sent != packed) SendWireRow<false>(targets.GetValue(sent % slots), sent % slots);
            p_->Set(trace::encoder_rows, launched);
        }
        for (uint32_t s = 0U; s < slots && s < packed; ++s) {
            if constexpr (Raw) WaitFlag<HardEvent::MTE3_MTE2>(s);
            else {
                WaitFlag<HardEvent::V_MTE2>(s);
                WaitFlag<HardEvent::MTE3_V>(s);
            }
        }
        p_->Set(prof::total_rows, launched);
        p_->Mark(prof::push_end);
    }
    // Rows separated by 64 tokens have the same fold lane. Gather just
    // our task rows into aligned 64-byte records, interleaving the lanes.
    __aicore__ inline LocalTensor<uint32_t> PlanRow(uint32_t role, uint32_t index)
    {
        return ub_[planBase + (role & 1U) * planSpan + index * 64U].template ReinterpretCast<uint32_t>();
    }
    __aicore__ inline void QueuePlan(uint32_t role, uint32_t begin, uint32_t end, uint32_t step)
    {
        const uint32_t n = lengths_[role];
        const bool strided = n > 32U && !(64U % step);
        const uint32_t period = strided ? 64U / step : listMax;
        for (uint32_t i = 0U; i < period && begin + i * step < end; ++i) {
            const uint32_t t = begin + i * step;
            const uint32_t blocks = strided ? (end - t + 63U) / 64U : 1U;
            const uint32_t offset = wire::FoldRow(capacity_, role, n, t);
            auto dst = PlanRow(role, i).template ReinterpretCast<uint8_t>();
            DataCopyPad(dst, UbxTransport::Tensor(folds_ + offset),
                DataCopyExtParams{uint16_t(blocks), 40U, 280U, 2U * (period - 1U), 0U},
                DataCopyPadExtParams<uint8_t>{false, 0U, 0U, 0U});
        }
    }
    __aicore__ inline uint32_t Dependencies(uint32_t map, uint32_t role)
    {
        const uint32_t local = map >> (8U * role);
        if (role & 1U) return local & 255U;
        return (local & 255U) | ((local & 65280U) ? halfBit : 0U) | (!role && (map >> 16U) ? peerBit : 0U);
    }
    __aicore__ inline uint64_t Inbox(uint32_t role, uint32_t t, uint32_t k)
    {
        if (k < 8U) return L::frames + uint64_t(L::Slot(role, t, k)) * L::frameStride;
        if (k == 8U) return partialBase + uint64_t((role >> 1U) * L::rows + t) * L::frameStride;
        return L::rx + uint64_t(t) * L::returnStride;
    }
    __aicore__ inline LocalTensor<uint64_t> FlagPage(uint32_t page)
    {
        return ub_[probeBase + page * pagePitch].template ReinterpretCast<uint64_t>();
    }
    __aicore__ inline void ProbeWire(uint32_t task, uint32_t page)
    {
        const uint32_t t = task & 511U, role = (task >> 9U) & 3U;
        const auto flags = FlagPage(page);
        // Pack just the requested K slots in ascending order. Each produces
        // one 32-bit bitmap even when fewer than 32 frames are present.
        uint32_t used = 0U;
        for (uint32_t bits = (task >> 11U) & 1023U; bits; bits &= bits - 1U) {
            const uint32_t k = __builtin_ctz(bits);
            GlobalTensor<uint64_t> in;
            in.SetGlobalBuffer(reinterpret_cast<__gm__ uint64_t*>(args_->peerMems[rank_] + bank_ + Inbox(role,t,k) + 504U));
            in.SetL2CacheHint(CacheMode::CACHE_MODE_DISABLE);
            DataCopyPad<uint64_t, PaddingMode::Compact>(flags[used], in,
                DataCopyExtParams{uint16_t(rawFrames), 8U, 504U, 0U, 0U},
                DataCopyPadExtParams<uint64_t>{false, 0U, 0U, 0U});
            used += 32U;
        }
        // Compare this page before the scalar consumer reaches it. Each
        // page owns a separate bitmap and completion event.
        SetFlag<HardEvent::MTE2_V>(page + 4U);
        WaitFlag<HardEvent::MTE2_V>(page + 4U);
        auto matches = ub_[probeBase + page * pagePitch + 2560U];
        Compares(matches, flags, (uint64_t(~epoch_) << 32U) | epoch_, CMPMODE::EQ, used);
        SetFlag<HardEvent::V_S>(page + 4U);
    }
    __aicore__ inline uint32_t WireReady(uint32_t task, uint32_t page, uint32_t& sizes, uint32_t& high)
    {
        const uint32_t remaining = (task >> 11U) & 1023U;
        auto flags = FlagPage(page);
        auto matches = ub_[probeBase + page * pagePitch + 2560U];
        WaitFlag<HardEvent::V_S>(page + 4U);
        uint32_t ready = 0U, index = 0U;
        for (uint32_t bits = remaining; bits; bits &= bits - 1U) {
            const uint32_t k = __builtin_ctz(bits);
            const uint64_t word = flags.GetValue(32U * index);
            const uint32_t n = uint32_t(word >> 32U) ^ ~epoch_;
            if (uint32_t(word) != epoch_ || n < WaveCodec::firstFrame || n > rawFrames) break;
            const uint32_t seen = matches.template ReinterpretCast<uint32_t>().GetValue(index++);
            const uint32_t mask = (1U << n) - 2U;
            if ((seen & mask) != mask) break;
            ready |= 1U << k;
            if (k < 6U) sizes |= n << (k * 5U);
            else high |= n << ((k - 6U) * 5U);
        }
        return ready;
    }
    __aicore__ inline uint32_t WireSize(uint32_t k, uint32_t lo, uint32_t hi)
    {
        return (k < 6U ? lo >> (5U * k) : hi >> (5U * (k - 6U))) & 31U;
    }
    __aicore__ inline void ReadWire(uint32_t role, uint32_t t, uint32_t k, uint32_t n, uint32_t s)
    {
        if (readLive_ & (1U << s)) WaitFlag<HardEvent::V_MTE2>(s);
        DataCopy(WireSlot(s), Payload(rank_, Inbox(role, t, k)), n * 512U);
        SetFlag<HardEvent::MTE2_V>(s);
        readLive_ |= 1U << s;
    }
    __aicore__ inline void ReadContribution(uint32_t role, uint32_t token, uint32_t bits,
                                            uint32_t low, uint32_t high, uint32_t seq)
    {
        const uint32_t k = __builtin_ctz(bits);
        ReadWire(role, token, k, WireSize(k, low, high), seq % 3U);
    }
    __aicore__ inline void RetirePacket(uint32_t slot)
    {
        if (outputLive_ & (1U << slot)) WaitFlag<HardEvent::MTE3_V>(slot + 3U);
    }
    __aicore__ inline void CompletePacket(uint32_t slot)
    {
        SetFlag<HardEvent::MTE3_V>(slot + 3U);
        outputLive_ |= 1U << slot;
        outputTurn_ ^= 1U;
    }
    uint32_t pendingReturn_ = 0U;
    __aicore__ inline void IssueReturn()
    {
        const uint32_t t = pendingReturn_ >> 8U;
        PostReturn<true>(t, (pendingReturn_ & 255U) * 512U, L::tx + uint64_t(t) * L::txStride);
        pendingReturn_ = 0U;
        WaveEnd(prof::subtotal_post0, t / 64U);
    }
    __aicore__ inline void Deliver(uint32_t role, uint32_t t, uint32_t n)
    {
        const uint32_t bytes = n * 512U;
        auto packet = WireSlot(3U + outputTurn_);
        if (role == 2U) {
            DataCopy(Payload(rank_, L::tx + uint64_t(t) * L::txStride), packet, bytes);
            CompletePacket(outputTurn_);
            if constexpr (Profile) {
                p_->Add(n == rawFrames ? prof::raw_returns : prof::packed_returns);
                p_->Add(prof::push_end, uint64_t(1U + (t >> 6U)) << (traceRun_ * 4U));
            }
            pendingReturn_ = (t << 8U) | n;
            if (!issued_) IssueReturn();
        } else {
            DataCopy(Gm(rank_ ^ 8U, Inbox(role ^ 1U, t, 8U)), packet, bytes);
            CompletePacket(outputTurn_);
            p_->Add(prof::partial_tokens);
            if (role == 3U) p_->First(prof::quiet_begin);
            p_->Add(prof::same_host_peer_mte_bytes, bytes);
            WaveEnd(prof::half_sent0, t / 64U);
        }
    }

    __aicore__ inline float WireGate(LocalTensor<uint32_t> row, uint32_t map, uint32_t role, uint32_t k)
    {
        if (k < 8U) return row.template ReinterpretCast<float>().GetValue(k);
        const uint32_t gates = k == 8U ? (map >> (8U * (role + 1U))) & 255U :
                                         ((map >> 16U) | (map >> 24U)) & 255U;
        return Single(gates) ? row.template ReinterpretCast<float>().GetValue(__builtin_ctz(gates)) : 1.0f;
    }
    // Submit as soon as the next independent reads have been issued. No
    // subsequent arrival or reduction is required to release a packet.
    __aicore__ inline void AfterInputIssue(uint32_t role, bool done, uint64_t start)
    {
        if (pendingReturn_) {
            IssueReturn();
            p_->Add(prof::route_wait_ticks, 1ULL << 32U);
        }
        if constexpr (Profile) if (role == 2U && done) {
            supplyBegin_ = start < lastPost_ ? lastPost_ : start;
            returnWait_ = 0U;
            if (bs_ <= 32U) p_->First(prof::final_end4);
        }
    }
    // K order is fixed. Task state changes only for a consumed prefix.
    // A one-contribution subtotal keeps the exact original BF16 and gate.
    __aicore__ __attribute__((noinline)) void ConsumeTask(uint32_t task, uint32_t take,
            uint32_t lo, uint32_t hi, uint32_t index)
    {
        const uint32_t t = task & 511U, role = (task >> 9U) & 3U;
        const uint32_t remaining = (task >> 11U) & 1023U;
        auto row = PlanRow(role, task >> 26U);
        const uint32_t map = row.GetValue(8U), initial = Dependencies(map, role);
        bool fresh = remaining == initial;
        const bool done = take == remaining;
        const uint64_t start = p_->Clock();
        if constexpr (Profile) {
            if (take & peerBit) {
                p_->First(prof::remote_ready_first);
                p_->Last(prof::remote_ready_last);
                WaveEnd(prof::subtotal_seen0, t / 64U);
            }
            if (take & halfBit) {
                WaveEnd(prof::half_seen0, t / 64U);
                if (role == 2U && bs_ <= 32U) p_->First(prof::final_end5);
            }
            if (role == 2U && done && (initial & halfBit) && (initial & 255U)) p_->Add(trace::host_inputs);
            if (!done) p_->Add(prof::expert_last_read);

            if (!role && (take & 511U)) p_->First(prof::partial_first_token);
        }
        if (role && Single(initial)) {
            if (role & 1U) p_->Add(prof::local_mte_bytes);
            const uint32_t k = __builtin_ctz(initial), n = WireSize(k, lo, hi);
            // A single ready packet, including a preweighted half, already
            // has the exact wire representation. Its registered inbox is
            // immutable for this bank, with the same lifetime as L::tx.
            if (role == 2U && lengths_[2] <= 32U) {
                AfterInputIssue(role, true, start);
                if constexpr (Profile) {
                    p_->Add(n == rawFrames ? prof::raw_returns : prof::packed_returns);
                    p_->Add(prof::push_end, uint64_t(1U + (t >> 6U)) << (traceRun_ * 4U));
                    if (bs_ <= 32U) p_->Add(prof::final_end6);
                }
                PostReturn<true>(t, n * 512U, Inbox(role, t, k));
                WaveEnd(prof::subtotal_post0, t / 64U);
                return;
            }
            if (outputLive_ & (1U << outputTurn_)) {
                WaitFlag<HardEvent::MTE3_V>(outputTurn_ + 3U);
                UbxTransport::Sync<HardEvent::V_MTE2>(7U);
            }
            DataCopy(WireSlot(3U + outputTurn_), Payload(rank_, Inbox(role,t,k)), n * 512U);
            AfterInputIssue(role, done, start);
            Fence<HardEvent::MTE2_MTE3>();
            Deliver(role, t, n);
            return;
        }
        auto acc = ub_[sumBase + index * sumBytes];
        // Keep short half sums in their final packet. The same-card
        // cross-host link still uses compression for multi-token loads.
        const bool raw = role && lengths_[role] <= ((role & 1U) ? 32U : 1U);
        const uint32_t dst = role && !raw ? 5U : 3U + outputTurn_;
        auto result = WireSlot(dst);
        uint32_t ahead = take;
        for (uint32_t depth = 0U; depth < 2U && ahead; ++depth) {
            ReadContribution(role, t, ahead, lo, hi, readTurn_ + depth);
            ahead &= ahead - 1U;
        }
        AfterInputIssue(role, done, start);
        if ((!role || raw) && done) RetirePacket(outputTurn_);
        auto* sum = reinterpret_cast<__ubuf__ float*>(Ptr(acc));
        auto* out = reinterpret_cast<__ubuf__ uint16_t*>(Ptr(result));
        for (uint32_t bits = take; bits;) {
            const uint32_t k = __builtin_ctz(bits);
            const uint32_t n = WireSize(k, lo, hi);
            const uint32_t s = readTurn_ % 3U;
            if (ahead) {
                ReadContribution(role, t, ahead, lo, hi, readTurn_ + 2U);
                ahead &= ahead - 1U;
            }
            ++readTurn_;
            bits &= bits - 1U;
            const float weight = WireGate(row, map, role, k);
            auto* input = Ptr(WireSlot(s));
            WaitFlag<HardEvent::MTE2_V>(s);
            // Pair equal-length ready inputs without delaying a prefix.
            if (bits && WireSize(__builtin_ctz(bits), lo, hi) == n) {
                const uint32_t k2 = __builtin_ctz(bits);
                bits &= bits - 1U;
                const uint32_t s2 = readTurn_++ % 3U;
                const float w2 = WireGate(row, map, role, k2);
                auto* next = Ptr(WireSlot(s2));
                WaitFlag<HardEvent::MTE2_V>(s2);
                // Keep the restore indices out of the decode VF's parameter
                // block. Both contributions still share one FP32 accumulator.
                WaveCodec::RestoreWirePair(input, next, n);
                PipeBarrier<PIPE_V>();
                if (n == rawFrames) {
                    if (done && !bits) {
                        if (fresh) WaveCodec::FinishPair<false, false, true>(input, next, sum, weight, w2, out);
                        else WaveCodec::FinishPair<false, false, false>(input, next, sum, weight, w2, out);
                    } else {
                        if (fresh) WaveCodec::DecodeAddPair<false, false, true>(input, next, sum, weight, w2);
                        else WaveCodec::DecodeAddPair<false, false, false>(input, next, sum, weight, w2);
                    }
                } else if (done && !bits) {
                    if (fresh) WaveCodec::FinishPair<true, true, true>(input, next, sum, weight, w2, out);
                    else WaveCodec::FinishPair<true, true, false>(input, next, sum, weight, w2, out);
                } else {
                    if (fresh) WaveCodec::DecodeAddPair<true, true, true>(input, next, sum, weight, w2);
                    else WaveCodec::DecodeAddPair<true, true, false>(input, next, sum, weight, w2);
                }
                SetFlag<HardEvent::V_MTE2>(s);
                SetFlag<HardEvent::V_MTE2>(s2);
                if (ahead) {
                    ReadContribution(role, t, ahead, lo, hi, readTurn_ + 1U);
                    ahead &= ahead - 1U;
                }
                p_->Add(prof::route_wait_ticks);
            } else {
                if (done && !bits) {
                    if (fresh) WaveCodec::ConsumeWire<true, true>(input, sum, weight, n, out);
                    else WaveCodec::ConsumeWire<false, true>(input, sum, weight, n, out);
                } else {
                    if (fresh) WaveCodec::ConsumeWire<true, false>(input, sum, weight, n, out);
                    else WaveCodec::ConsumeWire<false, false>(input, sum, weight, n, out);
                }
                SetFlag<HardEvent::V_MTE2>(s);
                p_->Add(prof::route_wait_ticks, 1U << 16U);
            }
            fresh = false;
        }
        if (!done) return;
        if (raw) {
            PipeBarrier<PIPE_V>();
            WaveCodec::StampRaw(Ptr(result), epoch_);
            Fence<HardEvent::V_MTE3>();
            Deliver(role, t, rawFrames);
        } else if (role) {
            RetirePacket(outputTurn_);
            PipeBarrier<PIPE_V>();
            WireEncode(result, WireSlot(3U + outputTurn_), outputTurn_);
            const uint32_t n = WireLength(outputTurn_);
            WaitFlag<HardEvent::V_MTE3>(outputTurn_ + 1U);
            Deliver(role, t, n);
        } else {
            Fence<HardEvent::V_MTE3>();
            DataCopy(UbxTransport::Tensor(output_ + t * rawBytes), result, rawBytes);
            CompletePacket(outputTurn_);
            p_->First(prof::final_first_token);
            p_->Last(prof::final_last_token);
            p_->Add(prof::final_tokens);
            WaveEnd(prof::final_end0, t / 64U);
        }
    }
    __aicore__ inline LocalTensor<uint32_t> Waiting()
    {
        return ub_[pendingBase].template ReinterpretCast<uint32_t>();
    }
    __aicore__ inline void Admit(uint32_t role, uint32_t t, uint32_t index, uint32_t& count)
    {
        const uint32_t map = PlanRow(role, index).GetValue(8U);
        const uint32_t deps = Dependencies(map, role);
        if (deps) Waiting().SetValue(count, t | (role << 9U) | (deps << 11U) | (count << 21U) | (index << 26U));
        else if (!role) {
            RetirePacket(outputTurn_);
            auto out = WireSlot(3U + outputTurn_);
            Duplicate(out.template ReinterpretCast<uint16_t>(), uint16_t(0), h);
            Fence<HardEvent::V_MTE3>();
            DataCopy(UbxTransport::Tensor(output_ + t * rawBytes), out, rawBytes);
            CompletePacket(outputTurn_);
            p_->Add(prof::final_tokens);
        }
        count += deps != 0U;
    }
    // Small lists have a private accumulator and probe page per task.
    // Refresh the missing suffix while the current prefix is being read.
    // A completed page is never reissued, even if the other task stalls.
    __aicore__ __attribute__((noinline)) void ProgressShort(uint32_t count)
    {
        uint32_t first = Waiting().GetValue(0U), second = 0U;
        ProbeWire(first, 0U);
        if (count == 2U) {
            second = Waiting().GetValue(1U);
            ProbeWire(second, 1U);
        }
        uint32_t live = (1U << count) - 1U;
        while (live) {
            for (uint32_t active = live; active; active &= active - 1U) {
                const uint32_t page = __builtin_ctz(active);
                const uint32_t current = page ? second : first, mask = (current >> 11U) & 1023U;
                const uint32_t role = (current >> 9U) & 3U;
                uint32_t lo = 0U, hi = 0U;
                if constexpr (Profile) if (role == 2U) {
                    p_->First(prof::final_end3);
                    p_->Add(prof::final_end1);
                    p_->Add(prof::final_end2, __builtin_popcount(mask));
                }
                const uint64_t start = p_->Clock();
                const uint32_t take = WireReady(current, page, lo, hi);
                p_->Elapsed(role ? prof::member_poll_ticks : prof::final_poll_ticks, start);
                if (take == mask) {
                    live ^= 1U << page;
                } else {
                    const uint32_t next = current ^ (take << 11U);
                    if (page) second = next;
                    else first = next;
                    Fence<HardEvent::S_MTE2>();
                    ProbeWire(next, page);
                    if constexpr (Profile) if (take) p_->Add(prof::final_end7);
                }
                if (take) ConsumeTask(current, take, lo, hi, page);
            }
            if (pendingReturn_) IssueReturn();
        }
    }
    // Keep two independent flag reads in flight. Reuse a consumed page
    // before decoding the selected data. Compact only unfinished tasks.
    __aicore__ __attribute__((noinline)) void ProgressWire(uint32_t count)
    {
        if (bs_ <= 32U && count <= 2U) {
            if (count) ProgressShort(count);
            return;
        }
        auto pending = Waiting();
        // Keep a private UB sum for every short-list task. On a long list
        // reserve the last sum for complete rows and the rest for the first
        // cross-host owners. Compaction never changes the original index.
        const bool fits = count <= kept;
        uint32_t singleton = count == 1U ? pending.GetValue(0U) : 0U;
        while (count) {
            const uint32_t depth = count < 2U ? 1U : 2U;
            uint32_t left = 0U;
            for (uint32_t i = 0U; i < depth; ++i)
                ProbeWire(count == 1U ? singleton : pending.GetValue(i), i);
            for (uint32_t i = 0U; i < count; ++i) {
                const uint32_t task = count == 1U ? singleton : pending.GetValue(i), page = i & 1U;
                const uint32_t mask = (task >> 11U) & 1023U;
                const uint32_t role = (task >> 9U) & 3U;
                uint32_t lo = 0U, hi = 0U;
                if constexpr (Profile) if (role == 2U && bs_ <= 32U) {
                    p_->First(prof::final_end3);
                    p_->Add(prof::final_end1);
                    p_->Add(prof::final_end2, __builtin_popcount(mask));
                }
                const uint64_t start = p_->Clock();
                const uint32_t take = WireReady(task, page, lo, hi);
                p_->Elapsed(role ? prof::member_poll_ticks : prof::final_poll_ticks, start);
                if (i + depth < count) {
                    Fence<HardEvent::S_MTE2>();
                    ProbeWire(pending.GetValue(i + depth), page);
                }
                const uint32_t row = task >> 26U;
                const bool resident = fits || (role == 2U && row < kept - 1U);
                const bool advance = take && (resident || take == mask);
                if (advance) {
                    const uint32_t index = fits ? (task >> 21U) & 31U : resident ? row : kept - 1U;
                    ConsumeTask(task, take, lo, hi, index);
                } else if (pendingReturn_) {
                    IssueReturn();
                }
                if (!advance || take != mask) {
                    const uint32_t next = advance ? task ^ (take << 11U) : task;
                    if (count == 1U) singleton = next;
                    else pending.SetValue(left, next);
                    ++left;
                }
            }
            if (pendingReturn_) IssueReturn();
            if (left) Fence<HardEvent::S_MTE2>();
            if (left == 1U && count > 1U) singleton = pending.GetValue(0U);
            count = left;
        }
    }
    __aicore__ inline void PairSchedule(uint32_t rows)
    {
        const uint32_t core = GetBlockIdx();
        const uint32_t far = lengths_[2] > lengths_[3] ? lengths_[2] : lengths_[3];
        const uint32_t owners = far < 32U ? far : 32U;
        const uint32_t senders = 56U - owners;
        const uint32_t id = core < owners ? senders + core : core - owners;
        // When the slices fit on disjoint cores, the opposite group's
        // half does not need to share a core with a QP owner or output.
        const bool disjoint = rows + lengths_[3] + lengths_[1] + lengths_[0] <= senders;
        scratch_ = ub_[sqBase];
        status_ = ub_[statusBase].template ReinterpretCast<uint32_t>();
        p_->Set(prof::role, core < owners ? 0U : 4U);
        uint32_t count = 0U;
        if (core < owners) {
            const uint32_t relay = disjoint ? lengths_[3] : (core + owners / 2U) % owners;
            if (core < lengths_[2]) QueuePlan(2U, core, lengths_[2], owners);
            if (relay < lengths_[3]) QueuePlan(3U, relay, lengths_[3], owners);
            Fence<HardEvent::MTE2_S>();
            p_->Mark(prof::route_arrive);
            p_->Mark(prof::partial_begin);
            for (uint32_t t = 0U, j = 0U; t < far; t += owners, ++j) {
                if (t + relay < lengths_[3]) Admit(3U, t + relay, j, count);
                if (t + core < lengths_[2]) Admit(2U, t + core, j, count);
            }
            ProgressWire(count);
            p_->Mark(prof::partial_end);
        } else {
            if (far <= 32U && lengths_[0] <= 32U && lengths_[1] <= 32U && rows <= senders * 64U)
                WireScatter<true>(rows, id, senders);
            else WireScatter<false>(rows, id, senders);
        }

        // All lanes can relay once their own first job ends. The two
        // half reductions only read independently produced member rows.
        const uint32_t remote = id - rows;
        const bool spare = disjoint && remote < lengths_[3];
        const uint32_t role = spare ? 3U : 1U;
        const uint32_t n = lengths_[role];
        const uint32_t step = n > 56U ? 56U : senders;
        const uint32_t begin = disjoint ? (spare ? remote : remote - lengths_[3]) : id;
        if (begin < n && begin < step) {
            if (core < owners) Fence<HardEvent::S_MTE2>();
            QueuePlan(role, begin, n, step);
            Fence<HardEvent::MTE2_S>();
            if (role == 1U) p_->Mark(prof::member_ready_first);
            if (core >= owners) p_->Mark(prof::partial_begin);
            count = 0U;
            for (uint32_t t = begin, j = 0U; t < n; t += step, ++j) Admit(role, t, j, count);
            ProgressWire(count);
            if (role == 1U) p_->Mark(prof::member_ready_last);
            if (core >= owners) p_->Mark(prof::partial_end);
        }

        const uint32_t first = disjoint ? remote - lengths_[3] - lengths_[1] : lengths_[0] * id / 56U;
        const uint32_t last = disjoint ? first + (first < lengths_[0]) : lengths_[0] * (id + 1U) / 56U;
        if (first < last) {
            p_->Mark(prof::source_begin);
            Fence<HardEvent::S_MTE2>();
            QueuePlan(0U, first, last, 1U);
            Fence<HardEvent::MTE2_S>();
            count = 0U;
            for (uint32_t t = first; t < last; ++t) Admit(0U, t, t - first, count);
            ProgressWire(count);
        }
        for (uint32_t bits = readLive_; bits; bits &= bits - 1U)
            WaitFlag<HardEvent::V_MTE2>(uint32_t(__builtin_ctz(bits)));
        for (uint32_t bits = outputLive_; bits; bits &= bits - 1U)
            WaitFlag<HardEvent::MTE3_V>(uint32_t(__builtin_ctz(bits)) + 3U);
        if (first < last) p_->Mark(prof::output_done);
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
        pipe.InitBuffer(arena, arenaBytes);
        ub_ = arena.Get<uint8_t>();
        a_ = ub_; b_ = ub_[16384U]; packet_ = ub_[24576U];
        sum_ = ub_[34816U].template ReinterpretCast<float>();
        routes_ = ub_[51200U]; scratch_ = ub_[55296U];
        tag_ = ub_[64512U].template ReinterpretCast<uint32_t>();
        status_ = ub_[65024U].template ReinterpretCast<uint32_t>();
        const uint32_t core = GetBlockIdx();
        q_ = core % lanes;
        if constexpr (Profile) {
            initCycle_ = p_->Clock();
            p_->Set(prof::init_done, initCycle_);
        }
        // Every core makes the same assignment from the four actual
        // source lengths. No task hand-off or shared completion counter.
        constexpr bool framed = h >= 1024U && h % 256U == 0U;
        const bool count = (framed && DirectTeam()) || core >= groupCores || (DirectTeam() && bs_ <= 2U * lanes && core < 24U);
        uint32_t rows = 0;
        if (count) rows = ExpertRows();
        else LoadLengths();
        if constexpr (framed) {
            if (planned_ && DirectTeam()) {
                PairSchedule(rows);
                return;
            }
        }
        // Borrow QP owners only while each active owner has at most one
        // return. Otherwise use all four teams to feed the remote card.
        const bool compact = DirectTeam() && planned_ && bs_ <= 2U * lanes &&
            lengths_[0] <= 2U * lanes && lengths_[1] <= 2U * lanes &&
            lengths_[2] <= 2U * lanes && lengths_[3] <= 2U * lanes;
        const uint32_t active = compact ? wire::ShortGatherMask(lengths_[2], lengths_[3]) : UINT32_MAX;
        const bool gather = compact ? (core < 16U && (active & (1U << core))) :
                                     core < lanes || (DirectTeam() && core < groupCores);
        const bool send = core >= groupCores || (compact && core < 24U && !gather);
        p_->Set(prof::role, gather ? 0U : send ? 4U : core / lanes);
        if (gather) Gather(compact);
        else if (send) {
            SendRows(rows, limit, active);
            if (DirectTeam() && core >= 5U * lanes)
                Relay(1U, wire::LocalRelayRows(core / lanes - 5U, planned_ ? lengths_[1] : UINT32_MAX));
        } else if (core < 3U * lanes) {
            Relay(core < 2U * lanes ? 3U : 1U, ~0ULL);
        }
        // Select the original resident for unplanned and medium lanes.
        // Short planned lanes distribute work by row inside Final.
        const uint32_t resident = !DirectTeam() || compact ? 3U : bs_ <= 32U ? 4U : 0U;
        Final(core / lanes == resident ? 0U : 1U, compact);
        if constexpr (Profile) p_->Add(prof::rdma_packets, uint64_t(__builtin_popcount(soloPeers_)) << 16U);
#if defined(DEEPEP_EP32_UDMA)
        if (drainPeer_ != UINT32_MAX) Drain(drainPeer_);
#endif
    }
};
}  // namespace UbxCombine::Ep32
