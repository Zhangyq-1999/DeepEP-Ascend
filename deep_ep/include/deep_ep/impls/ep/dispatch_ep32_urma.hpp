#pragma once

#include <device/gm2gm/engine/shmem_device_udma.h>
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>

namespace deep_ep::ep32_roce {
inline constexpr aclshmemx_udma_op_config_t deferRo{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_RO};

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
    static constexpr uint32_t descriptors = batch * 8U * sizeof(uint32_t);
    static constexpr uint32_t indexOffset = data.relayReadIndexWireOffset - data.headerWireOffset;
    static constexpr uint32_t metaBytes = DispatchDedupAlign(indexOffset + Layout::kNumTopk * 8U, 32U);
    static constexpr bool supported = Layout::kNumVecCores >= 40 && Layout::kSenderLanes >= 2 &&
        data.packedPayloadBytes >= descriptors + 2U * depth * metaBytes && plan.end + 2U * qps * 512U <= data.relayOffset + data.relayBytes;

    Context& ctx;
    __ubuf__ Layout* ub;
    uint32_t used = 0U;
#ifdef DEEPEP_EP32_STAGES
    uint64_t first = 0, last = 0, loadWait = 0, issue = 0;
    uint32_t fm = 0, clos = 0, mirrors = 0, self = 0, submits = 0, runs = 0, prefetch = 0;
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
#endif
    }

    // Up to 8 requests per public submit. The packet's existing 512-byte
    // markers cover every block, so expert rows do not need another ready.
    __aicore__ inline void Send(uint32_t peer, __gm__ uint8_t* src, __ubuf__ const uint32_t* list, uint32_t n)
    {
        aclshmemx_submit_state_t state{};
        auto* dst = comm::RemoteAddress(ctx.view, peer, ctx.window_offset + data.dispatchOffset);
        for (uint32_t i = 0U; i < n; ++i) {
            const uint32_t desc = list[i];
            Submit(peer, dst + uint64_t(desc >> 9U) * stride, src + (desc & 511U) * stride, stride, state, i + 1U == n);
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
        auto* word = reinterpret_cast<__ubuf__ uint32_t*>(ub->buffers.sender.hidden[0]);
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
        asc_sync_notify(PIPE_MTE2, PIPE_S, event_t(lane));
    }

    __aicore__ inline void Expand(uint32_t role, uint32_t source, uint32_t count, Stripe stripe,
                                  uint64_t input, uint64_t image, uint64_t done, uint64_t valid)
    {
        const uint32_t rank = ctx.view.rank, group = rank >> 3U;
        auto* local = ctx.view.local_ptr() + ctx.window_offset;
        auto* src = local + input;
        auto* list = reinterpret_cast<__ubuf__ uint32_t*>(ub->buffers.sender.hidden[0]);
        uint32_t pending[8]{};
        const bool secondary = (role & 1U) != 0U;
        uint32_t lane = 0U, busy = 0U, selfSlot = 0U;
        if (secondary && !valid) return;
        Load(src, stripe.begin, math::min<uint32_t>(depth, stripe.end - stripe.begin), lane);
        for (uint32_t pos = stripe.begin; pos < stripe.end; pos += depth, lane ^= 1U) {
            const uint32_t n = math::min<uint32_t>(depth, stripe.end - pos);
            const uint32_t next = pos + n, other = lane ^ 1U;
            if (next < stripe.end) {
                Load(src, next, math::min<uint32_t>(depth, stripe.end - next), other);
#ifdef DEEPEP_EP32_STAGES
                ++prefetch;
#endif
            }
#ifdef DEEPEP_EP32_STAGES
            const uint64_t begin = ctx.profile->Clock();
#endif
            asc_sync_wait(PIPE_MTE2, PIPE_S, event_t(lane));
#ifdef DEEPEP_EP32_STAGES
            loadWait += ctx.profile->Clock() - begin;
#endif
            auto* buf = ub->buffers.sender.hidden[0] + descriptors + lane * depth * metaBytes;
            for (uint32_t i = 0U; i < n; ++i) {
                const uint32_t token = pos + i;
                const uint64_t bit = uint64_t(1U) << (token - stripe.begin);
                if (secondary && !(valid & bit)) continue;
                auto* meta = buf + i * metaBytes;
                auto* hdr = reinterpret_cast<__ubuf__ uint32_t*>(meta);
                if (!secondary && (hdr[4] & (1U << (group ^ 1U)))) valid |= bit;
                if (!(hdr[4] & (1U << group))) continue;
                auto* index = reinterpret_cast<__ubuf__ uint32_t*>(meta + indexOffset);
                bool loaded = false;
                for (uint32_t e = 0; e < hdr[5]; ++e) {
                    const uint32_t entry = index[2U * e], expert = RouteExpert(entry), peer = expert / localExperts;
                    if ((peer >> 3U) != group) continue;
                    const uint32_t region = ((source + peer) & 31U) * localExperts + expert % localExperts;
                    const uint32_t slot = region * capacity + RouteOrdinal(entry);
                    if (peer == rank) {
                        auto* row = ub->buffers.sender.wire + selfSlot * stride;
                        if (!loaded) {
                            const auto event = event_t(selfSlot);
                            if (busy & (1U << selfSlot)) asc_sync_wait(PIPE_MTE3, PIPE_MTE2, event);
                            asc_copy_gm2ub_align(row, src + token * stride, 1U, stride, 0U, 0U, false,
                                                 asc_load_l2_cache_mode::NORMAL_FIRST_VICTIM, stride, stride);
                            asc_sync_notify(PIPE_MTE2, PIPE_MTE3, event);
                            asc_sync_wait(PIPE_MTE2, PIPE_MTE3, event);
                            loaded = true;
                        }
                        asc_copy_ub2gm_align(local + data.dispatchOffset + uint64_t(slot) * stride, row, 1U, stride,
                                             asc_store_l2_cache_mode::NOTALLOC_CLEAN, stride, stride);
#ifdef DEEPEP_EP32_STAGES
                        ++self;
#endif
                        continue;
                    }
                    const uint32_t p = peer & 7U;
                    list[p * batch + pending[p]++] = (slot << 9U) | token;
                    if (pending[p] == batch) {
                        Send(peer, src, list + p * batch, batch);
                        pending[p] = 0U;
                    }
                }
                if (loaded) {
                    asc_sync_notify(PIPE_MTE3, PIPE_MTE2, event_t(selfSlot));
                    busy |= 1U << selfSlot;
                    selfSlot ^= 1U;
                }
            }
        }
        for (uint32_t i = 1U; i < 8U; ++i) {
            const uint32_t p = (rank + i) & 7U;
            if (pending[p]) Send((rank & ~7U) | p, src, list + p * batch, pending[p]);
        }
        if (!secondary) Mirror(src, image, done, count, stripe.begin, valid);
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
