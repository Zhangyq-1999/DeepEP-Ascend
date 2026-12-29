#pragma once

#include <simt_api/common_functions.h>
#include <simt_api/device_functions.h>
#include <simt_api/device_warp_functions.h>
#include <device/gm2gm/engine/shmem_device_udma.h>
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>

namespace deep_ep::ep32_roce {
inline constexpr aclshmemx_udma_op_config_t deferRo{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_RO};

// A warp partitions two consecutive 32-route chunks. Each lane keeps
// the prefix of its destination, so duplicates retain source-slot order.
template <uint32_t Step, uint32_t Index, uint32_t Local, uint32_t Capacity>
__simt_vf__ __launch_bounds__(32) inline void CompactRoutes(__ubuf__ const uint32_t* headers,
        __ubuf__ uint32_t* list, __ubuf__ uint32_t* counts, uint32_t group, uint32_t source,
        uint32_t start, uint32_t n, uint32_t valid)
{
    const uint32_t lane = threadIdx.x;
    const bool mirror = lane < n && (headers[lane * Step + 4U] & (1U << (group ^ 1U)));
    const uint32_t active = asc_ballot(mirror);
    uint32_t running = 0U;
    for (uint32_t base = 0; base < 64U; base += 32U) {
        const uint32_t row = (base + lane) >> 3U, k = lane & 7U;
        auto* hdr = headers + row * Step;
        const bool present = row < n && ((valid >> row) & 1U) && k < hdr[5];
        const uint32_t entry = present ? hdr[Index + k * 2U] : 0U;
        const uint32_t expert = entry & 65535U, peer = expert / Local;
        const bool keep = present && (peer >> 3U) == group;
        uint32_t mask = asc_ballot(keep);
        for (uint32_t bit = 1U; bit < 8U; bit <<= 1U) {
            const uint32_t set = asc_ballot(peer & bit);
            mask &= lane & bit ? set : ~set;
        }
        const uint32_t p = peer & 7U;
        const uint32_t matching = asc_shfl(mask, int32_t(p), 32);
        const uint32_t prefix = asc_shfl(running, int32_t(p), 32);
        if (keep) {
            const uint32_t region = ((source + peer) & 31U) * Local + expert % Local;
            const uint32_t slot = region * Capacity + (entry >> 16U);
            list[p * 64U + prefix + __popc(matching & ((1U << lane) - 1U))] = (slot << 9U) | (start + row);
        }
        running += __popc(mask);
    }
    if (lane < 8U) counts[lane] = running;
    if (lane == 0U) counts[8] = active;
}

// Build the route image while the first quantization input is in flight.
// A lane owns one original K slot. The prefix histogram stops at the core
// boundary, so duplicates inside this slice must be counted in input order.
template <uint32_t Local>
__simt_vf__ __launch_bounds__(256) inline void RouteHeaders(__ubuf__ const int32_t* ids,
        __ubuf__ const uint16_t* prefix, __ubuf__ const float* weights, __ubuf__ float* saved,
        __ubuf__ uint32_t* masks, __ubuf__ uint32_t* records, uint32_t rank, uint32_t first, uint32_t n)
{
    const uint32_t i = threadIdx.x, t = i >> 3U, k = i & 7U, shift = i & 24U;
    const uint32_t expert = t < n ? uint32_t(ids[i]) : UINT32_MAX;
    const bool ok = expert < 32U * Local;
    const uint32_t mask = (asc_ballot(ok) >> shift) & 255U;
    uint32_t groups = 0;
    for (uint32_t g = 0; g < 4U; ++g)
        if (asc_ballot(ok && expert / (8U * Local) == g) & (255U << shift)) groups |= 1U << g;
    if (t >= n) return;
    auto* row = records + t * 32U;
    if (!k) {
        row[0] = rank;
        row[1] = first + t;
        row[2] = 0U;
        row[3] = uint32_t(EpServerDedupTokenType::Direct);
        row[4] = groups;
        row[5] = __popc(mask);
        row[6] = mask;
        row[7] = 0U;
        masks[t] = mask;
    }
    saved[i] = ok ? weights[i] : 0.0f;
    const uint32_t entry = __popc(mask & ((1U << k) - 1U));
    if (ok) {
        uint32_t pos = prefix[(expert / 64U) * 128U + expert % 64U + 1U];
        for (uint32_t j = 0; j < i; ++j) pos += uint32_t(ids[j]) == expert;
        row[8U + entry * 2U] = expert | (pos << 16U);
        reinterpret_cast<__ubuf__ float*>(row)[9U + entry * 2U] = weights[i];
    }
    if (k >= __popc(mask)) row[8U + k * 2U] = row[9U + k * 2U] = 0U;
}

// Scatter the precomputed header directly into its two wire fields.
__simd_vf__ inline void SetRoute(__ubuf__ uint32_t* header, __ubuf__ uint32_t* index,
                                 __ubuf__ uint32_t* row)
{
    vector_uint32_t meta, routes;
    asc_loadalign(meta, row);
    asc_loadalign(routes, row + 8U);
    uint32_t head = 8U, count = 16U;
    asc_storealign(header, meta, asc_update_mask_b32(head));
    asc_storealign(index, routes, asc_update_mask_b32(count));
}

// The prepack, received stripe and mirror images stay immutable until the
// owning AIV drains its queues. Each target expert reads the same packet.
// The destination slot identifies which route in the packet belongs to it.
template <class Layout, class Context>
struct Fanout {
    using L = typename Layout::layout_t;
    static constexpr auto data = L::kData;
    static constexpr auto plan = Layout::kPrepack;
    static constexpr uint32_t stride = uint32_t(data.tokenStride);
    static constexpr uint32_t capacity = Layout::kNumMaxTokensPerRank;
    static constexpr uint32_t localExperts = L::kNumLocalExperts;
    static constexpr uint32_t batch = 8U;
    static constexpr uint32_t depth = 8U;
    static constexpr uint32_t descriptors = 64U * 8U * sizeof(uint32_t) + 96U;
    static constexpr uint32_t indexOffset = data.relayReadIndexWireOffset - data.headerWireOffset;
    static constexpr uint32_t metaBytes = DispatchDedupAlign(indexOffset + Layout::kNumTopk * 8U, 32U);
    static constexpr bool supported = Layout::kNumTopk == 8U && Layout::kNumVecCores >= 40 && Layout::kSenderLanes >= 2 &&
        data.packedPayloadBytes >= descriptors + 2U * depth * metaBytes && plan.end + 2U * qps * 512U <= data.relayOffset + data.relayBytes;

    Context& ctx;
    __ubuf__ Layout* ub;
    uint32_t used = 0U;
#ifdef DEEPEP_EP32_STAGES
    uint64_t first = 0, last = 0, loadWait = 0, issue = 0, markerWait = 0;
    uint32_t fm = 0, clos = 0, mirrors = 0, self = 0, submits = 0, runs = 0, prefetch = 0, requests = 0;
#endif

    __aicore__ inline void Submit(uint32_t peer, __gm__ uint8_t* dst, __gm__ uint8_t* src, uint32_t bytes,
                                  aclshmemx_submit_state_t& state, bool final, bool marker = false)
    {
        auto* scratch = ub->buffers.sender.hidden[1];
        const uint32_t qp = ctx.core.index;
#ifdef DEEPEP_EP32_STAGES
        const uint64_t start = ctx.profile->Clock();
#endif
        if (!final) {
            aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, deferRo>(
                dst, src, scratch, bytes, peer, qp, EVENT_ID5, aclshmemx_defer_t(state));
        } else {
            if (marker)
                aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_SO>(
                    dst, src, scratch, bytes, peer, qp, EVENT_ID5, aclshmemx_submit_t(state));
            else
                aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_RO>(
                    dst, src, scratch, bytes, peer, qp, EVENT_ID5, aclshmemx_submit_t(state));
            used |= 1U << peer;
#ifdef DEEPEP_EP32_STAGES
            if (!first) first = start;
            ++submits;
#endif
        }
#ifdef DEEPEP_EP32_STAGES
        last = ctx.profile->Clock();
        issue += last - start;
        ++requests;
#endif
    }

    // Up to 8 requests per public submit. The packet's existing 512-byte
    // markers cover every block, so expert rows do not need another ready.
    __aicore__ inline void Send(uint32_t peer, __gm__ uint8_t* src, __ubuf__ const uint32_t* list, uint32_t n)
    {
        aclshmemx_submit_state_t state{};
        auto* dst = comm::RemoteAddress(ctx.view, peer, ctx.window_offset + data.dispatchOffset);
        for (uint32_t i = 0U; i < n;) {
            const uint32_t start = i, desc = list[i++];
            while (i < n && list[i] == list[i - 1U] + 513U) ++i;
            Submit(peer, dst + uint64_t(desc >> 9U) * stride, src + (desc & 511U) * stride, (i - start) * stride, state, i == n);
        }
#ifdef DEEPEP_EP32_STAGES
        if ((peer ^ ctx.view.rank) < 4U) fm += n;
        else clos += n;
#endif
    }

    // Adjacent active rows share a request. Publish the bitmap on the same
    // ordered SQ, from a separate per-stripe TX record which survives Quiet.
    __aicore__ inline void Mirror(__gm__ uint8_t* src, uint64_t image, uint64_t done,
                                  uint32_t count, uint32_t start, uint64_t active)
    {
        const uint32_t peer = ctx.view.rank ^ 8U;
        const uint64_t base = ctx.window_offset;
        auto* local = ctx.view.local_ptr() + base;
        const uint64_t tx = done + 2U * qps * 512U;
        auto* word = reinterpret_cast<__ubuf__ uint32_t*>(ub->buffers.sender.hidden[0] + descriptors - 32U);
        word[0] = ctx.magic;
        word[1] = count;
        word[2] = ~ctx.magic;
        word[3] = uint32_t(active);
        word[4] = uint32_t(active >> 32U);
        asc_sync_notify(PIPE_S, PIPE_MTE3, EVENT_ID0);
        asc_sync_wait(PIPE_S, PIPE_MTE3, EVENT_ID0);
        asc_copy_ub2gm_align(local + tx, reinterpret_cast<__ubuf__ uint8_t*>(word), 1U, 32U,
                             asc_store_l2_cache_mode::NOTALLOC_CLEAN, 32U, 32U);
        asc_sync_notify(PIPE_MTE3, PIPE_S, EVENT_ID0);
        aclshmemx_submit_state_t state{};
        uint32_t pending = 0U;
        auto* dst = comm::RemoteAddress(ctx.view, peer, base + image);
        while (active) {
            const uint32_t bit = uint32_t(__builtin_ctzll(active));
            const uint64_t rest = active >> bit;
            const uint32_t n = rest == ~uint64_t(0U) ? 64U : uint32_t(__builtin_ctzll(~rest));
            const uint32_t off = (start + bit) * stride;
            Submit(peer, dst + off, src + off, n * stride, state, ++pending == batch);
            pending &= batch - 1U;
            active &= active + (uint64_t(1U) << bit);
#ifdef DEEPEP_EP32_STAGES
            ++runs;
            mirrors += n;
#endif
        }
        asc_sync_wait(PIPE_MTE3, PIPE_S, EVENT_ID0);
        Submit(peer, comm::RemoteAddress(ctx.view, peer, base + done), local + tx, 32U, state, true, true);
    }

    __aicore__ inline void Load(__gm__ uint8_t* src, uint32_t pos, uint32_t n, uint32_t lane)
    {
        // Only fetch the header and the route directory. UDMA already reads
        // the payload from GM. The H4096 K8 slice is 96 B instead of 4608 B.
        auto* buf = ub->buffers.sender.hidden[0] + descriptors + lane * depth * metaBytes;
        asc_copy_gm2ub_align(buf, src + pos * stride + data.headerWireOffset, n, metaBytes, 0U, 0U, false,
                             asc_load_l2_cache_mode::NORMAL_FIRST_VICTIM, stride, metaBytes);
        asc_sync_notify(PIPE_MTE2, PIPE_V, event_t(lane));
    }

    __aicore__ inline void Expand(uint32_t role, uint32_t source, uint32_t count, Stripe stripe,
                                  uint64_t input, uint64_t image, uint64_t done, uint64_t valid)
    {
        const uint32_t rank = ctx.view.rank;
        auto* local = ctx.view.local_ptr() + ctx.window_offset;
        auto* src = local + input;
        auto* arena = ub->buffers.sender.hidden[0];
        auto* list = reinterpret_cast<__ubuf__ uint32_t*>(arena);
        auto* sizes = list + 8U * 64U;
        auto* mark = arena + descriptors - 32U;
        auto* words = reinterpret_cast<__ubuf__ uint32_t*>(mark);
        const bool secondary = (role & 1U) != 0U;
        uint32_t lane = 0U, busy = 0U, selfSlot = 0U;
        if (!secondary) Load(src, stripe.begin, math::min<uint32_t>(depth, stripe.end - stripe.begin), lane);
        for (uint32_t pos = stripe.begin; pos < stripe.end; pos += depth, lane ^= 1U) {
            const uint32_t n = math::min<uint32_t>(depth, stripe.end - pos);
            const uint32_t next = pos + n, other = lane ^ 1U;
            const uint64_t tile = done + ((pos - stripe.begin) / depth) * 32U;
#ifdef DEEPEP_EP32_STAGES
            uint64_t begin = ctx.profile->Clock();
#endif
            if (secondary) {
                // First tile's header was read to discover the source length.
                if (tile != done) {
                    do {
                        asc_copy_gm2ub_align(mark, local + tile, 1U, 32U, 0U, 0U, false,
                                             asc_load_l2_cache_mode::NOTALLOC_CLEAN, 32U, 32U);
                        asc_sync_notify(PIPE_MTE2, PIPE_S, EVENT_ID0);
                        asc_sync_wait(PIPE_MTE2, PIPE_S, EVENT_ID0);
                    } while (words[0] != ctx.magic || words[2] != ~ctx.magic);
                    valid = words[3];
                }
#ifdef DEEPEP_EP32_STAGES
                if (tile != done) {
                    const uint64_t ready = ctx.profile->Clock();
                    markerWait += ready - begin;
                    begin = ready;
                }
                if (role == 3U && next == stripe.end) ctx.profile->Detail(106U, begin);
#endif
                if (!valid) continue;
                Load(src, pos, n, lane);
            } else if (next < stripe.end) {
                Load(src, next, math::min<uint32_t>(depth, stripe.end - next), other);
#ifdef DEEPEP_EP32_STAGES
                ++prefetch;
#endif
            }
            asc_sync_wait(PIPE_MTE2, PIPE_V, event_t(lane));
            auto* hdr = reinterpret_cast<__ubuf__ const uint32_t*>(arena + descriptors + lane * depth * metaBytes);
            asc_vf_call<CompactRoutes<metaBytes / 4U, indexOffset / 4U, localExperts, capacity>>(
                dim3(32), hdr, list, sizes, rank >> 3U, source, pos, n, secondary ? uint32_t(valid) : 255U);
            asc_sync_notify(PIPE_V, PIPE_S, EVENT_ID0);
            asc_sync_wait(PIPE_V, PIPE_S, EVENT_ID0);
#ifdef DEEPEP_EP32_STAGES
            loadWait += ctx.profile->Clock() - begin;
#endif
            if (!secondary) Mirror(src, image, tile, count, pos, sizes[8]);
#ifdef DEEPEP_EP32_STAGES
            if (role == 2U && (pos == stripe.begin || next == stripe.end)) {
                const uint64_t posted = ctx.profile->Clock();
                if (pos == stripe.begin) ctx.profile->Detail(63U, posted);
                if (next == stripe.end) ctx.profile->Detail(30U, posted);
            }
#endif
            // Skip empty bins. Serve a single batch before revisiting any
            // busy peer, keeping the compacted slot order within the queue.
            const uint32_t start = 1U + ((ctx.core.index + pos / depth) % 7U);
            uint32_t active = 0U;
            for (uint32_t i = 0U; i < 7U; ++i) {
                const uint32_t p = (rank + 1U + ((start - 1U + i) % 7U)) & 7U;
                const uint32_t total = sizes[p];
                if (!total) continue;
                Send((rank & ~7U) | p, src, list + p * 64U, math::min<uint32_t>(batch, total));
                if (total > batch) active |= 1U << p;
            }
            for (uint32_t j = batch; active; j += batch) {
                for (uint32_t todo = active; todo; todo &= todo - 1U) {
                    const uint32_t p = __builtin_ctz(todo), left = sizes[p] - j;
                    Send((rank & ~7U) | p, src, list + p * 64U + j, math::min<uint32_t>(batch, left));
                    if (left <= batch) active &= ~(1U << p);
                }
            }
            const uint32_t total = sizes[rank & 7U];
            auto* own = list + (rank & 7U) * 64U;
            for (uint32_t j = 0U; j < total; selfSlot ^= 1U) {
                const uint32_t token = own[j] & 511U;
                auto* row = ub->buffers.sender.wire + selfSlot * stride;
                const auto event = event_t(selfSlot);
                if (busy & (1U << selfSlot)) asc_sync_wait(PIPE_MTE3, PIPE_MTE2, event);
                asc_copy_gm2ub_align(row, src + token * stride, 1U, stride, 0U, 0U, false,
                                     asc_load_l2_cache_mode::NORMAL_FIRST_VICTIM, stride, stride);
                asc_sync_notify(PIPE_MTE2, PIPE_MTE3, event);
                asc_sync_wait(PIPE_MTE2, PIPE_MTE3, event);
                do {
                    const uint32_t slot = own[j++] >> 9U;
                    asc_copy_ub2gm_align(local + data.dispatchOffset + uint64_t(slot) * stride, row, 1U, stride,
                                         asc_store_l2_cache_mode::NOTALLOC_CLEAN, stride, stride);
                } while (j < total && (own[j] & 511U) == token);
                asc_sync_notify(PIPE_MTE3, PIPE_MTE2, event);
                busy |= 1U << selfSlot;
            }
#ifdef DEEPEP_EP32_STAGES
            self += total;
#endif
        }
        for (uint32_t i = 0; i < 2U; ++i)
            if (busy & (1U << i)) asc_sync_wait(PIPE_MTE3, PIPE_MTE2, event_t(i));
    }

    __aicore__ inline void Drain()
    {
#ifdef DEEPEP_EP32_STAGES
        const uint64_t start = ctx.profile->Clock();
#endif
        while (used) {
            const uint32_t peer = uint32_t(__builtin_ctz(used));
            aclshmemx_udma_qp_quiet(peer, ctx.core.index);
            used &= used - 1U;
        }
#ifdef DEEPEP_EP32_STAGES
        // Sender-only aliases of receive records. Never extend the native layout.
        ctx.profile->Detail(31U, markerWait);
        ctx.profile->Detail(37U, requests);
        ctx.profile->Detail(96U, first);
        ctx.profile->Detail(97U, last);
        ctx.profile->Detail(98U, submits);
        ctx.profile->Detail(99U, fm + clos);
        ctx.profile->Detail(100U, runs);
        ctx.profile->Detail(101U, issue);
        ctx.profile->Detail(102U, loadWait);
        ctx.profile->Detail(103U, prefetch);
        ctx.profile->Detail(104U, first ? start : 0U);
        ctx.profile->Detail(105U, first ? ctx.profile->Clock() : 0U);
#endif
    }
};
}  // namespace deep_ep::ep32_roce
