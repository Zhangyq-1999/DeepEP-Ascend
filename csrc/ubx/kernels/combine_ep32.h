// EP32: each half reduces on the owner's lane. Only the paired lane crosses hosts.
#pragma once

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
#if defined(DEEPEP_EP32_UDMA)
inline constexpr aclshmemx_udma_op_config_t roDefer{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_RO};
inline constexpr aclshmemx_udma_op_config_t soDefer{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_SO};
#endif

// Roles relative to the source rank: 0=source, 1=other local half,
// 2=paired RoCE endpoint, 3=other remote half. K slots retain their identity.
template <uint32_t Experts, bool Profile>
class PairedReduce {
    static constexpr uint32_t h = wire::bf16Hidden;
    static constexpr uint32_t lanes = wire::qps;
    static constexpr uint32_t groupCores = 4U * lanes;
    const __gm__ UbxTransport::Args* args_;
    StageProfile<Profile>* p_;
    uint32_t rank_, epoch_, q_, bs_, issued_ = 0U;
    uint64_t bank_;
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
    __aicore__ inline void Publish(uint32_t peer, uint64_t off, uint32_t value)
    {
        Fence<HardEvent::MTE3_S>();
        tag_.SetValue(0, epoch_);
        tag_.SetValue(1, ~epoch_);
        tag_.SetValue(2, value);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(peer, off), tag_.template ReinterpretCast<uint8_t>(), 32U);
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
    // QP index is the physical core, 0..7. Each operation has private UB
    // scratch and an immutable symmetric GM source until the one tail Quiet.
    __aicore__ inline void Post(uint64_t tx, uint64_t rx, uint32_t bytes)
    {
        const uint32_t peer = rank_ ^ 16U;
        UbxTransport::Put(args_, peer, UbxTransport::RemoteAddress(args_, peer, bank_ + rx),
                          args_->peerMems[rank_] + bank_ + tx, bytes, scratch_[128U * issued_++]);
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes);
        p_->Add(prof::rdma_packets);
    }
    __aicore__ inline bool Encode()
    {
        const uint64_t begin = p_->Clock();
        WaveCodec::Encode<true>(Ptr(a_), Ptr(packet_), reinterpret_cast<__ubuf__ uint32_t*>(status_.GetPhyAddr()));
        Fence<HardEvent::V_S>();
        p_->Elapsed(prof::encode_ticks, begin);
        return WaveCodec::Fits(status_.GetValue(0));
    }
#if defined(DEEPEP_EP32_UDMA)
    // The logical sender has an exclusive QP index even on shared Jettys.
    // The SO following each row is the only readiness predicate the reducer needs.
    // A batch stays on one PE and one QP. At most 16 operations use 1 KiB of UB.
    aclshmemx_submit_state_t pending_{};
    uint32_t pendingRows_ = 0U, usedPeers_ = 0U;
    __aicore__ inline uint64_t Stage()
    {
        return L::stage + uint64_t(GetBlockIdx() - groupCores) * L::stageStride;
    }
    __aicore__ inline void QueueMember(uint32_t peer, uint32_t key, uint32_t row, bool packed, bool last)
    {
        const uint32_t qp = GetBlockIdx() - groupCores;
        const uint64_t off = Stage() + 512U + uint64_t(row % L::tile) * wire::shortBytes;
        auto* local = args_->peerMems[rank_] + bank_;
        auto* src = expert_ + uint64_t(row) * L::raw;
        if (packed) {
            src = local + off;
            DataCopy(Gm(rank_, off), packet_, wire::shortBytes);
            Fence<HardEvent::MTE3_S>();
        }
        auto* scratch = Ptr(scratch_);
        auto* dst = UbxTransport::RemoteAddress(args_, peer, bank_ + L::member + key * L::raw);
        auto* ready = UbxTransport::RemoteAddress(args_, peer, bank_ + L::memberFlag + key * 32U);
        auto* tag = local + Stage() + (packed ? 32U : 0U);
        aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, roDefer>(
            dst, src, scratch, wire::RowBytes(packed), peer, qp, EVENT_ID5, aclshmemx_defer_t(pending_));
        ++pendingRows_;
        if (last || pendingRows_ == 8U) {
            aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, ACLSHMEMX_UDMA_OP_CONFIG_SO>(
                ready, tag, scratch, 32U, peer, qp, EVENT_ID5, aclshmemx_submit_t(pending_));
            pendingRows_ = 0U;
            usedPeers_ |= 1U << (peer & 7U);
            p_->Add(prof::udma_batches);
        } else {
            aclshmemx_udma_qp_put_nbi<uint8_t, PIPE_MTE3, soDefer>(
                ready, tag, scratch, 32U, peer, qp, EVENT_ID5, aclshmemx_defer_t(pending_));
        }
        p_->Add(prof::udma_rows);
        p_->Add(prof::udma_bytes, wire::RowBytes(packed) + 32U);
    }
    __aicore__ inline void RetireTile()
    {
        // One tile covers normal loads. Only an overfull expert partition
        // needs to retire a previous tile before reusing its compressed slots.
        while (usedPeers_) {
            const uint32_t peer = (rank_ & ~7U) | uint32_t(__builtin_ctz(usedPeers_));
            const uint64_t begin = p_->Clock();
            aclshmemx_udma_qp_quiet(peer, GetBlockIdx() - groupCores);
            p_->Elapsed(prof::udma_quiet_ticks, begin);
            usedPeers_ &= usedPeers_ - 1U;
            p_->Add(prof::udma_quiets);
        }
    }
#endif
    __aicore__ inline void Scatter(uint32_t row, uint32_t source, uint32_t token, uint32_t slot,
                                   bool useUdma, bool last)
    {
        const uint32_t peer = wire::Owner(rank_, source);
        const uint32_t key = L::Slot(wire::Role(rank_, source), token, slot);
        p_->First(prof::expert_first_read);
        DataCopy(a_, UbxTransport::Tensor(expert_ + uint64_t(row) * L::raw), L::raw);
        Fence<HardEvent::MTE2_V>();
        const bool packed = Encode();
        const uint32_t bytes = wire::RowBytes(packed);
        Fence<HardEvent::V_MTE3>();
#if defined(DEEPEP_EP32_UDMA)
        if (useUdma && peer != rank_) QueueMember(peer, key, row, packed, last);
        else
#else
        (void)useUdma;
        (void)last;
#endif
        {
            DataCopy(Gm(peer, L::member + key * L::raw), packed ? packet_ : a_, bytes);
            Publish(peer, L::memberFlag + key * 32U, packed);
        }
        p_->Add(packed ? prof::packed_members : prof::raw_members);
        p_->Add(prof::expert_read_bytes, L::raw);
        p_->Add(prof::members_pushed);
        if (peer != rank_) {
            const bool fm = (rank_ ^ peer) < 4U;
            p_->First(fm ? prof::fm_first : prof::clos_first);
            p_->Last(fm ? prof::fm_last : prof::clos_last);
            p_->Add(fm ? prof::fm_bytes : prof::clos_bytes, bytes + 32U);
            if (!useUdma) p_->Add(prof::same_host_peer_mte_bytes, bytes + 32U);
        }
    }
    __aicore__ inline void SendRows(uint32_t limit)
    {
        auto count = status_.template ReinterpretCast<int32_t>();
        GlobalTensor<int32_t> prefix, triples;
        prefix.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(counts_));
        triples.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        DataCopyPad(count, prefix[Experts - 1U], {1U, 4U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
        Fence<HardEvent::MTE2_S>();
        const uint32_t rows = uint32_t(count.GetValue(0));
        if (rows > limit) { Trap(); return; }
        p_->Set(prof::total_rows, rows);
        const uint32_t n = GetBlockNum() - groupCores, i = GetBlockIdx() - groupCores;
        const auto part = wire::Producer(rows, i, n);
        // One compact scan per tile, ordered by source wave, remote host first.
        // The sender's own BS is never a bound on another rank's token ID.
        constexpr uint32_t tile = L::tile;
#if defined(DEEPEP_EP32_UDMA)
        const bool useUdma = rows >= 256U * 8U;
        if (useUdma) {
            Publish(rank_, Stage(), 0U);
            Publish(rank_, Stage() + 32U, 1U);
            Fence<HardEvent::MTE3_S>();
        }
        constexpr uint32_t peers = 8U;
#else
        constexpr bool useUdma = false;
        constexpr uint32_t peers = 1U;
#endif
        auto table = ub_[65536].template ReinterpretCast<int32_t>();
        auto next = ub_[81920].template ReinterpretCast<uint32_t>();
        p_->Mark(prof::push_begin);
        for (uint32_t first = part.begin; first < part.end; first += tile) {
            const uint32_t size = part.end - first < tile ? part.end - first : tile;
            DataCopyPad(table, triples[first * 3U], {1U, size * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
            uint32_t head[16U * peers];
            for (uint32_t j = 0; j < 16U * peers; ++j) head[j] = size;
            Fence<HardEvent::MTE2_S>();
            for (uint32_t j = size; j-- > 0U;) {
                const uint32_t src = table.GetValue(3U * j);
                const uint32_t token = table.GetValue(3U * j + 1U);
                const uint32_t phase = 2U * (token / 64U) + (((src ^ rank_) >> 4U) ^ 1U);
                const uint32_t bucket = phase * peers + ((src - rank_ - i) & (peers - 1U));
                next.SetValue(j, head[bucket]);
                head[bucket] = j;
            }
            for (uint32_t b = 0; b < 16U * peers; ++b)
                for (uint32_t j = head[b]; j < size; j = next.GetValue(j))
                    Scatter(first + j, table.GetValue(3U * j), table.GetValue(3U * j + 1U),
                            table.GetValue(3U * j + 2U), useUdma, next.GetValue(j) == size);
#if defined(DEEPEP_EP32_UDMA)
            RetireTile();
#endif
        }
        p_->Mark(prof::expert_last_read);
        Fence<HardEvent::MTE3_S>();
        p_->Mark(prof::push_end);
    }

    __aicore__ inline uint64_t Routes(uint32_t role) { return L::routes + (role * lanes + q_) * L::planStride; }
    __aicore__ inline uint64_t RouteFlag(uint32_t role) { return L::routeFlag + (role * lanes + q_) * 32U; }

    // Build one eight-row slice per wave. The first 32 bytes contain the
    // unchanged FP32 weights; word 8 holds four disjoint K-slot masks.
    __aicore__ inline void PublishRoutes()
    {
        const uint32_t n = wire::LaneRows(bs_, q_);
        for (uint32_t j = 0; j < n; j += 8U) {
            const uint32_t count = n - j < 8U ? n - j : 8U;
            const uint32_t t = wire::LaneToken(q_, j);
            DataCopy(a_[j * 64U], UbxTransport::Tensor(ids_ + t * 64U), count * 64U);
            DataCopy(b_[j * 32U], UbxTransport::Tensor(weights_ + t * 32U), count * 32U);
        }
        Fence<HardEvent::MTE2_S>();
        auto ids = a_.template ReinterpretCast<int32_t>();
        auto weights = b_.template ReinterpretCast<uint32_t>();
        auto dst = routes_.template ReinterpretCast<uint32_t>();
        for (uint32_t j = 0; j < n; ++j) {
            uint32_t masks = 0;
            for (uint32_t k = 0; k < 8U; ++k) {
                // IDs are little-endian int64, validated by Dispatch.
                const int32_t expert = ids.GetValue(16U * j + 2U * k);
                dst.SetValue(16U * j + k, weights.GetValue(8U * j + k));
                if (expert >= 0)
                    masks |= 1U << (8U * wire::Role(rank_, uint32_t(expert) / (Experts / 32U)) + k);
            }
            dst.SetValue(16U * j + 8U, masks);
        }
        Fence<HardEvent::S_MTE3>();
        if (n) DataCopy(Gm(rank_, Routes(0)), routes_, n * 64U);
        Publish(rank_, RouteFlag(0), n);
        Fence<HardEvent::MTE3_S>();
        if (n) Post(Routes(0), Routes(2), n * 64U);
        Post(RouteFlag(0), RouteFlag(2), 32U);
        p_->Mark(prof::route_post);
        ForwardRoutes(1U, n);
    }
    __aicore__ inline void ForwardRoutes(uint32_t targetRole, uint32_t n)
    {
        if (n) DataCopy(Gm(rank_ ^ 8U, Routes(targetRole)), routes_, n * 64U);
        Publish(rank_ ^ 8U, RouteFlag(targetRole), n);
        p_->Add(prof::clos_bytes, n * 64U + 32U);
    }
    __aicore__ inline uint32_t ReadRoutes(uint32_t role)
    {
        const uint32_t n = Observed(RouteFlag(role), prof::route_wait_ticks);
        if (n) {
            DataCopy(routes_, Gm(rank_, Routes(role)), n * 64U);
            Fence<HardEvent::MTE2_S>();
        }
        p_->Mark(prof::route_arrive);
        return n;
    }
    __aicore__ inline uint32_t Mask(uint32_t row, uint32_t role)
    {
        return (routes_.template ReinterpretCast<uint32_t>().GetValue(row * 16U + 8U) >> (8U * role)) & 255U;
    }
    __aicore__ inline float Weight(uint32_t row, uint32_t k)
    {
        return routes_.template ReinterpretCast<float>().GetValue(row * 16U + k);
    }
    __aicore__ inline bool LoadMember(uint32_t role, uint32_t t, uint32_t k, LocalTensor<uint8_t> out)
    {
        const uint32_t slot = L::Slot(role, t, k);
        const bool packed = Observed(L::memberFlag + slot * 32U, prof::member_poll_ticks) != 0U;
        WaveEnd(prof::member_seen0, t / 64U);
        p_->First(prof::member_ready_first);
        p_->Last(prof::member_ready_last);
        DataCopy(out, Gm(rank_, L::member + slot * L::raw), wire::RowBytes(packed));
        return packed;
    }
    template <bool First>
    __aicore__ inline void Pair(bool pa, bool pb, float wa, float wb)
    {
        if (pa && pb) WaveCodec::DecodeAddPair<true, true, First>(Ptr(a_), Ptr(b_), Accum(), wa, wb);
        else if (pa) WaveCodec::DecodeAddPair<true, false, First>(Ptr(a_), Ptr(b_), Accum(), wa, wb);
        else if (pb) WaveCodec::DecodeAddPair<false, true, First>(Ptr(a_), Ptr(b_), Accum(), wa, wb);
        else WaveCodec::DecodeAddPair<false, false, First>(Ptr(a_), Ptr(b_), Accum(), wa, wb);
    }
    __aicore__ inline void Fold(bool first, bool packed, float weight)
    {
        if (first) WaveCodec::FoldRow<true, false>(Ptr(a_), Accum(), weight, packed);
        else WaveCodec::FoldRow<false, false>(Ptr(a_), Accum(), weight, packed);
    }
    // Fixed order within each half. Do not wait for an unrelated sender, or
    // for completion of the other 63 tokens in the same wave.
    __aicore__ inline void ReduceHalf(uint32_t role, uint32_t row, uint32_t mask)
    {
        const uint32_t t = wire::LaneToken(q_, row);
        bool first = true;
        while (mask) {
            const uint32_t ka = __builtin_ctz(mask);
            mask &= mask - 1U;
            const bool pa = LoadMember(role, t, ka, a_);
            const float wa = Weight(row, ka);
            if (mask) {
                const uint32_t kb = __builtin_ctz(mask);
                mask &= mask - 1U;
                const bool pb = LoadMember(role, t, kb, b_);
                const float wb = Weight(row, kb);
                Fence<HardEvent::MTE2_V>();
                if (first) Pair<true>(pa, pb, wa, wb);
                else Pair<false>(pa, pb, wa, wb);
            } else {
                Fence<HardEvent::MTE2_V>();
                Fold(first, pa, wa);
            }
            Fence<HardEvent::V_MTE2>();
            first = false;
        }
    }
    __aicore__ inline bool Single(uint32_t mask) { return mask && !(mask & (mask - 1U)); }
    __aicore__ inline uint32_t HalfKey(uint32_t role, uint32_t row)
    {
        return (role >> 1U) * L::rows + wire::LaneToken(q_, row);
    }
    // The opposite half forwards a singleton unchanged. A multi-member
    // half stays FP32 until both halves have been combined on this host.
    __aicore__ inline void RelayHalf(uint32_t role)
    {
        const uint32_t n = ReadRoutes(role);
        p_->Mark(prof::partial_begin);
        for (uint32_t j = 0; j < n; ++j) {
            const uint32_t mask = Mask(j, role);
            if (!mask) continue;
            const uint32_t key = HalfKey(role, j);
            const uint64_t off = L::halfData + key * 2U * L::raw;
            bool packed = false;
            uint32_t bytes = 2U * L::raw;
            if (Single(mask)) {
                packed = LoadMember(role, wire::LaneToken(q_, j), __builtin_ctz(mask), a_);
                bytes = wire::RowBytes(packed);
                Fence<HardEvent::MTE2_MTE3>();
                DataCopy(Gm(rank_ ^ 8U, off), a_, bytes);
            } else {
                ReduceHalf(role, j, mask);
                Fence<HardEvent::V_MTE3>();
                DataCopy(Gm(rank_ ^ 8U, off), sum_.template ReinterpretCast<uint8_t>(), bytes);
            }
            Publish(rank_ ^ 8U, L::halfFlag + key * 32U, packed);
            WaveEnd(prof::half_sent0, j / 8U);
            p_->First(prof::partial_first_token);
            p_->Last(prof::partial_last_token);
            p_->Add(prof::partial_tokens);
            p_->Add(prof::clos_bytes, bytes + 32U);
        }
        Fence<HardEvent::MTE3_S>();
        p_->Mark(prof::partial_end);
    }
    __aicore__ inline bool LoadHalf(uint32_t role, uint32_t j, bool single, bool toSum = false)
    {
        const uint32_t key = HalfKey(role, j);
        const bool packed = Observed(L::halfFlag + key * 32U, prof::half_wait_ticks) != 0U;
        WaveEnd(prof::half_seen0, j / 8U);
        DataCopy(toSum ? sum_.template ReinterpretCast<uint8_t>() : a_, Gm(rank_, L::halfData + key * 2U * L::raw),
                 single ? wire::RowBytes(packed) : 2U * L::raw);
        return packed;
    }
    __aicore__ inline void ReduceHost(uint32_t role, uint32_t j, uint32_t own, uint32_t other)
    {
        ReduceHalf(role, j, own);
        if (!other) return;
        const bool single = Single(other);
        // An opposite-half FP32 subtotal can initialize the accumulator directly.
        const bool packed = LoadHalf(role, j, single, !single && !own);
        Fence<HardEvent::MTE2_V>();
        if (single) {
            Fold(!own, packed, Weight(j, __builtin_ctz(other)));
        } else if (own) {
            Add(sum_, sum_, a_.template ReinterpretCast<float>(), h);
        }
        Fence<HardEvent::V_MTE2>();
    }
    __aicore__ inline uint32_t StageReturn(uint32_t j, uint64_t dst, uint32_t& formats)
    {
        const uint32_t own = Mask(j, 2U), other = Mask(j, 3U);
        if (!(own | other)) return 0U;
        bool packed;
        auto data = a_;
        if (Single(own | other)) {
            // A single remote expert can be passed straight through both hops.
            // Its gate is applied exactly once at the source, not here.
            packed = own ? LoadMember(2U, wire::LaneToken(q_, j), __builtin_ctz(own), a_)
                         : LoadHalf(2U, j, true);
            Fence<HardEvent::MTE2_MTE3>();
        } else {
            ReduceHost(2U, j, own, other);
            PipeBarrier<PIPE_V>();
            Cast(a_.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, h);
            PipeBarrier<PIPE_V>();
            packed = Encode();
            if (packed) data = packet_;
            Fence<HardEvent::V_MTE3>();
        }
        const uint32_t bytes = wire::RowBytes(packed);
        formats |= uint32_t(packed) << (j & 1U);
        DataCopy(Gm(rank_, dst), data, bytes);
        Fence<HardEvent::MTE3_MTE2>();
        p_->Add(packed ? prof::packed_returns : prof::raw_returns);
        return bytes;
    }
    __aicore__ inline void CrossHost()
    {
        PublishRoutes();
        const uint32_t n = ReadRoutes(2U);
        ForwardRoutes(3U, n);
        p_->Mark(prof::partial_begin);
        for (uint32_t j = 0; j < n; j += 2U) {
            const uint32_t t = wire::LaneToken(q_, j);
            const uint32_t off = t * L::raw, tag = (t / 2U) * 32U;
            uint32_t formats = 0U;
            uint32_t bytes = StageReturn(j, L::tx + off, formats);
            if (j + 1U < n) bytes += StageReturn(j + 1U, L::tx + off + bytes, formats);
            if (!bytes) continue;
            if (bytes > L::raw) p_->Add(prof::merged_returns);
            Publish(rank_, L::txFlag + tag, formats);
            Post(L::tx + off, L::rx + off, bytes);
            Fence<HardEvent::MTE3_S>();
            // HNS 1825 ordered same-QP WRITE. No dependence on another QP's order.
            Post(L::txFlag + tag, L::rxFlag + tag, 32U);
            WaveEnd(prof::subtotal_post0, j / 8U);
            p_->First(prof::partial_send_first);
            p_->Last(prof::partial_send_last);
        }
        p_->Mark(prof::partial_end);
        p_->Mark(prof::quiet_begin);
        UbxTransport::Quiet(rank_ ^ 16U, scratch_[128U * issued_]);
        p_->Mark(prof::quiet_end);
    }
    __aicore__ inline void Final()
    {
        const uint32_t n = ReadRoutes(0U);
        p_->Mark(prof::source_begin);
        uint32_t formats = 0U, cursor = 0U;
        bool seen = false;
        for (uint32_t j = 0; j < n; ++j) {
            const uint32_t t = wire::LaneToken(q_, j);
            const uint32_t own = Mask(j, 0U), other = Mask(j, 1U), remote = Mask(j, 2U) | Mask(j, 3U);
            if (!(j & 1U)) { cursor = t * L::raw; seen = false; }
            if (own | other) ReduceHost(0U, j, own, other);
            if (remote) {
                if (!seen) {
                    formats = Observed(L::rxFlag + (t / 2U) * 32U, prof::final_poll_ticks);
                    WaveEnd(prof::subtotal_seen0, j / 8U);
                    seen = true;
                    p_->First(prof::remote_ready_first);
                    p_->Last(prof::remote_ready_last);
                }
                const bool packed = (formats >> (j & 1U)) & 1U;
                const uint32_t bytes = wire::RowBytes(packed);
                DataCopy(a_, Gm(rank_, L::rx + cursor), bytes);
                cursor += bytes;
                Fence<HardEvent::MTE2_V>();
                if (Single(remote)) Fold(!(own | other), packed, Weight(j, __builtin_ctz(remote)));
                else if (own | other) WaveCodec::FoldRow<false, true>(Ptr(a_), Accum(), 1.0f, packed);
                else WaveCodec::FoldRow<true, true>(Ptr(a_), Accum(), 1.0f, packed);
            } else if (!(own | other)) {
                Duplicate(sum_, 0.0f, h);
            }
            PipeBarrier<PIPE_V>();
            Cast(b_.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, h);
            Fence<HardEvent::V_MTE3>();
            DataCopy(UbxTransport::Tensor(output_ + t * L::raw), b_, L::raw);
            Fence<HardEvent::MTE3_MTE2>();
            WaveEnd(prof::final_end0, j / 8U);
            p_->First(prof::final_first_token);
            p_->Last(prof::final_last_token);
            p_->Add(prof::final_tokens);
        }
        Fence<HardEvent::MTE3_S>();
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
        pipe.InitBuffer(arena, 96U * 1024U);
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
        if (core < lanes) CrossHost();
        else if (core < 2U * lanes) RelayHalf(3U);
        else if (core < 3U * lanes) RelayHalf(1U);
        else if (core < groupCores) Final();
        else SendRows(limit);
    }
};
}  // namespace UbxCombine::Ep32
