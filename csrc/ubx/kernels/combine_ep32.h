// EP32: each half reduces on the owner's lane. Only the paired lane crosses hosts.
#pragma once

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
}  // namespace trace
#if defined(DEEPEP_EP32_UDMA)
inline constexpr aclshmemx_udma_op_config_t roDefer{0U, 0U, 0U, ACLSHMEMX_UDMA_ODR_RO};
#endif

// One peer per scanner on the sustained UDMA path. The full rank-local
// index includes the peer bitmaps and is also the compressor work queue.
__simt_vf__ __launch_bounds__(256) inline void IndexRows(__ubuf__ const int32_t* triples, __ubuf__ uint32_t* index,
        uint32_t first, uint32_t n, uint32_t peer, uint32_t shard, uint32_t shards)
{
    for (uint32_t i = threadIdx.x; i < n; i += 256U) {
        const uint32_t owner = triples[i * 3U];
        if ((owner & 7U) != (peer & 7U)) continue;
        const uint32_t token = triples[i * 3U + 1U];
        const uint32_t bucket = 4U * (token >> 6U) + (3U - ((owner ^ peer) >> 3U));
        if (bucket % shards != shard) continue;
        const uint32_t slot = (token & 63U) * 8U + triples[i * 3U + 2U];
        index[bucket * 512U + slot] = first + i + 1U;
    }
}

__simt_vf__ __launch_bounds__(256) inline void BucketBits(__ubuf__ const uint32_t* index, __ubuf__ uint32_t* bits,
                                                         uint32_t groups)
{
    const uint32_t lane = threadIdx.x & 31U;
    for (uint32_t i = threadIdx.x; i < groups * 512U; i += 256U) {
        const uint32_t mask = asc_ballot(index[i] != 0U);
        if (!lane) bits[i >> 5U] = mask;
    }
}

__simt_vf__ __launch_bounds__(32) inline void ShortRange(__ubuf__ const int32_t* triples,
                                                        __ubuf__ uint32_t* out, uint32_t n)
{
    uint32_t high = 0U;
    for (uint32_t i = threadIdx.x; i < n; i += 32U) high |= uint32_t(triples[3U * i + 1U]) >> 5U;
    const uint32_t m = asc_ballot(high != 0U);
    if (!threadIdx.x) out[0] = m;
}

// Four tokens per warp. Keep the masks and producer lanes in original
// slot order, including invalid routes and duplicate expert ranks.
template <uint32_t Local>
__simt_vf__ __launch_bounds__(256) inline void PlanRoutes(__ubuf__ const int32_t* ids,
        __ubuf__ const uint32_t* weights, __ubuf__ uint32_t* rows, uint32_t n, uint32_t rank)
{
    const uint32_t lane = threadIdx.x, shift = lane & 24U, k = lane & 7U;
    for (uint32_t start = 0; start < n; start += 32U) {
        const uint32_t j = start + lane / 8U;
        const uint32_t id = j < n ? uint32_t(ids[16U * j + 2U * k]) : UINT32_MAX;
        const bool valid = id < 32U * Local;
        const uint32_t peer = id / Local;
        uint32_t mask = 0U, producers = valid ? (peer & 7U) << (3U * k) : 0U;
        for (uint32_t r = 0U; r < 4U; ++r)
            mask |= ((asc_ballot(valid && ((peer ^ rank) >> 3U) == r) >> shift) & 255U) << (8U * r);
        for (uint32_t hop = 1U; hop < 8U; hop <<= 1U)
            producers |= asc_shfl(producers, int32_t((lane & 31U) ^ hop), 32);
        if (j < n) {
            rows[16U * j + k] = weights[j * 8U + k];
            rows[16U * j + 8U + k] = k == 0U ? mask : k == 1U ? producers : 0U;
        }
    }
}

// A full 512-byte frame carries its own generation. Move the displaced
// eight bytes into the last frame, which always has room for the trailer.
// For a raw row the trailer occupies a seventeenth frame.
__simt_vf__ __launch_bounds__(32) inline void StampFrames(__ubuf__ uint32_t* data, uint32_t n, uint32_t epoch)
{
    const uint32_t i = threadIdx.x;
    if (i >= n) return;
    auto* tag = data + i * 128U + 126U;
    if (i + 1U < n) {
        auto* tail = data + n * 126U + i * 2U;
        tail[0] = tag[0];
        tail[1] = tag[1];
    }
    tag[0] = epoch;
    tag[1] = ~epoch ^ n;
}
__simt_vf__ __launch_bounds__(32) inline void FrameMask(__ubuf__ uint32_t* flags, uint32_t epoch)
{
    const uint32_t i = threadIdx.x;
    const uint32_t n = flags[7] ^ ~epoch;
    const bool legal = (n >= 12U && n <= 15U) || n == 17U;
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
    static constexpr uint32_t h = wire::bf16Hidden;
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
    __aicore__ inline void Publish(uint32_t peer, uint64_t off, uint32_t value, uint32_t offset = 0U)
    {
        Fence<HardEvent::MTE3_S>();
        tag_.SetValue(0, epoch_);
        tag_.SetValue(1, ~epoch_);
        tag_.SetValue(2, value);
        tag_.SetValue(3, offset);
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
                          args_->peerMems[rank_] + bank_ + tx, bytes, scratch_[issued_]);
        issued_ += 128U;
        p_->First(prof::first_wqe);
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes);
        p_->Add(prof::rdma_packets);
    }
    __aicore__ inline uint32_t PackedFrames(uint32_t misses)
    {
        const uint32_t frames = (WaveCodec::body + misses + 511U) >> 9U;
        return frames < 16U ? frames : 0U;
    }
    __aicore__ inline uint32_t Encode(LocalTensor<uint8_t> raw, LocalTensor<uint8_t> packet)
    {
        const uint64_t begin = p_->Clock();
        WaveCodec::Encode<false>(Ptr(raw), Ptr(packet), reinterpret_cast<__ubuf__ uint32_t*>(status_.GetPhyAddr()));
        Fence<HardEvent::V_S>();
        p_->Elapsed(prof::encode_ticks, begin);
        return PackedFrames(status_.GetValue(0));
    }
    // Scatter and startup helpers own the same arena at different times.
    // Three raw/encoded pairs occupy [0, 55296), below the public SQ scratch.
    static constexpr uint32_t slots = 3U, codecStride = L::raw + 10240U;
    static constexpr uint32_t firstLocal = 2U;
    uint32_t storing_ = 0U;
    __aicore__ inline LocalTensor<uint8_t> Raw(uint32_t s) { return ub_[s * codecStride]; }
    __aicore__ inline LocalTensor<uint8_t> Packet(uint32_t s) { return ub_[s * codecStride + L::raw]; }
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
        DataCopy(raw, UbxTransport::Tensor(expert_ + uint64_t(row) * L::raw), L::raw);
        UbxTransport::Sync<HardEvent::MTE2_V>(s);
        WaveCodec::Encode<!Dense>(Ptr(raw), Ptr(Packet(s)), reinterpret_cast<__ubuf__ uint32_t*>(Format(s).GetPhyAddr()));
        SetFlag<HardEvent::V_S>(s);
        if constexpr (Dense) SetFlag<HardEvent::V_MTE3>(s);
        p_->Add(prof::expert_read_bytes, L::raw);
        p_->Add(trace::encoder_rows);
    }
    __aicore__ inline uint32_t FinishCodec(uint32_t s)
    {
        const uint64_t start = p_->Clock();
        WaitFlag<HardEvent::V_S>(s);
        const uint32_t packed = PackedFrames(Format(s).GetValue(0));
        p_->Elapsed(prof::encode_ticks, start);
        WaitFlag<HardEvent::V_MTE3>(s);
        return packed;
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
        Duplicate(index, 0U, groups * L::groupSlots);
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
                                   dst, first, n, peer, i / 8U, shards);
            if (chunk + 2U < chunks) SetFlag<HardEvent::V_MTE2>(s);
        }
        PipeBarrier<PIPE_V>();
        asc_vf_call<BucketBits>(dim3(256), reinterpret_cast<__ubuf__ const uint32_t*>(dst),
                                reinterpret_cast<__ubuf__ uint32_t*>(Bits(0U).GetPhyAddr()), groups);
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
    // The first 32 token IDs go directly to their final slots. This rule
    // depends on the source token alone, even if ranks have different BS.
    __aicore__ inline void Direct(uint32_t peer, uint32_t key, uint32_t row)
    {
        if (peer == rank_) {
            Publish(rank_, L::memberFlag + key * 32U, firstLocal + row);
            p_->Add(trace::local_rows);
        } else {
            p_->First(prof::expert_first_read);
            DataCopy(a_, UbxTransport::Tensor(expert_ + uint64_t(row) * L::raw), L::raw);
            Fence<HardEvent::MTE2_MTE3>();
            DataCopy(Gm(peer, L::member + key * L::raw), a_, L::raw);
            Publish(peer, L::memberFlag + key * 32U, 0U);
            p_->Add(prof::expert_read_bytes, L::raw);
            p_->Add(prof::raw_members);
            p_->Add(prof::same_host_peer_mte_bytes, L::raw + 32U);
            CountLink(peer, L::raw + 32U);
        }
        p_->Add(prof::members_pushed);
    }
    static constexpr uint32_t framed = UINT32_MAX;
    static constexpr uint32_t signalOffset = 192U, prefixOffset = 256U, helperOffset = 224U;
    static constexpr uint32_t rxMaps = 158720U;
    static_assert(tableUb + 2U * 128U + 64U * 320U + 128U <= rxMaps);
    static_assert(rxMaps + lanes * signalOffset <= 160U * 1024U);
    // The common 12-frame case transfers just the presence plane. Only
    // nonuniform groups need the two extra bitplanes for the frame delta.
    struct DenseSize {
        uint32_t rows = 0U, frames = 0U;
        __aicore__ inline uint32_t MapBytes() const { return !rows ? 0U : frames == rows * 12U ? 64U : 192U; }
        __aicore__ inline uint32_t Bytes() const { return frames * 512U; }
    };
    __aicore__ inline void SendFrames(uint32_t peer, uint32_t g, uint32_t n)
    {
        Publish(peer, RxTag(rank_, g) + signalOffset, framed);
        uint32_t keys[slots], queued = 0U, retired = 0U, bytes = 32U;
        uint32_t w = 0U;
        uint64_t todo = Bits(g).GetValue(0U);
        while (retired < n) {
            while (queued < n && queued - retired < slots) {
                while (!todo) todo = Bits(g).GetValue(++w);
                const uint32_t bit = w * 64U + uint32_t(__builtin_ctzll(todo));
                todo &= todo - 1U;
                const uint32_t s = queued++ % slots;
                keys[s] = Key(g, bit);
                IssueCodec<false>(Index().GetValue(g * 512U + bit) - 1U, s);
            }
            const uint32_t s = retired++ % slots;
            const uint64_t start = p_->Clock();
            WaitFlag<HardEvent::V_S>(s);
            const uint32_t frames = wire::FrameCount(WaveCodec::body + Format(s).GetValue(0));
            p_->Elapsed(prof::encode_ticks, start);
            auto data = frames == 17U ? Raw(s) : Packet(s);
            asc_vf_call<StampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(data.GetPhyAddr()), frames, epoch_);
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(peer, L::frames + uint64_t(keys[s]) * L::frameStride), data, frames * 512U);
            SetFlag<HardEvent::MTE3_MTE2>(s);
            storing_ |= 1U << s;
            bytes += frames * 512U;
            p_->Add(frames == 17U ? prof::raw_members : prof::packed_members);
        }
        CountLink(peer, bytes);
        p_->Add(prof::same_host_peer_mte_bytes, bytes);
        p_->Add(prof::members_pushed, n);
        WaveEnd(prof::member_seen0, g >> 2U);
    }
#if defined(DEEPEP_EP32_UDMA)
    // Keep the three codec slots live across bitmap words. Packed rows
    // are appended consecutively, skipped rows retain their BF16 source.
    __aicore__ inline DenseSize EncodeGroup(uint32_t peer, uint32_t group, uint32_t prefix, DenseSize& submitted)
    {
        auto bits = Bits(group);
        auto format = Formats();
        const uint64_t target = Tx(peer, group);
        uint32_t queued = 0U, retired = 0U;
        DenseSize packed;
        uint32_t keys[slots];
        for (uint32_t w = 0; w < 24U; ++w) format.SetValue(w, 0ULL);
        uint32_t word = 0U;
        uint64_t todo = bits.GetValue(0);
        while (word < 8U || retired < queued) {
            if (word < 8U && !todo) {
                if (++word < 8U) todo = bits.GetValue(word);
                continue;
            }
            if (word < 8U && queued < L::denseRows) {
                const uint32_t pos = word * 64U + uint32_t(__builtin_ctzll(todo));
                todo &= todo - 1U;
                const uint32_t slot = queued++ % slots;
                keys[slot] = pos;
                IssueCodec<true>(Index().GetValue(group * 512U + pos) - 1U, slot);
                if (queued - retired < slots) continue;
            } else {
                word = 8U;
                if (queued == retired) break;
            }
            const uint32_t slot = retired++ % slots;
            const uint32_t frames = FinishCodec(slot);
            if (frames) {
                if (prefix && packed.rows == prefix && !submitted.rows) {
                    // Snapshot the immutable prefix while the next two rows
                    // are already in flight. Only the remaining rows need
                    // the final directory. No dependency on the tail SO.
                    const uint64_t tx = TxTag(peer, group) + prefixOffset;
                    Fence<HardEvent::S_MTE3>();
                    DataCopy(Gm(rank_, tx), ub_[formatUb], packed.MapBytes());
                    aclshmemx_submit_state_t state{};
                    uint32_t pending = 0U;
                    SubmitDense(peer, group, tx, 0U, packed, true, state, pending);
                    p_->Add(trace::streamed_rows, packed.rows);
                    p_->First(prof::partial_send_first);
                    p_->Last(prof::partial_send_last);
                    submitted = packed;
                }
                const uint32_t pos = keys[slot], w = pos >> 6U;
                const uint64_t bit = 1ULL << (pos & 63U);
                format.SetValue(w, format.GetValue(w) | bit);
                if (frames & 1U) format.SetValue(w + 8U, format.GetValue(w + 8U) | bit);
                if (frames & 2U) format.SetValue(w + 16U, format.GetValue(w + 16U) | bit);
                DataCopy(Gm(rank_, target + packed.Bytes()), Packet(slot), frames * 512U);
                ++packed.rows;
                packed.frames += frames;
                SetFlag<HardEvent::MTE3_MTE2>(slot);
                storing_ |= 1U << slot;
            }
        }
        if (packed.rows) {
            Fence<HardEvent::S_MTE3>();
            DataCopy(Gm(rank_, TxTag(peer, group)), ub_[formatUb], packed.MapBytes());
        }
        return packed;
    }
    // One scanner serves a sender and two independent encoders. Transfer
    // only the populated span. A helper owns immutable, disjoint buckets.
    __aicore__ inline void ShareIndex(uint32_t i)
    {
        uint32_t groups = L::groups;
        while (groups > 3U) {
            uint64_t any = 0U;
            for (uint32_t w = 0; w < 8U; ++w) any |= Bits(groups - 1U).GetValue(w);
            if (any) break;
            --groups;
        }
        if (groups > 3U) {
            p_->Add(trace::shared_bytes, groups * (2048U + 64U));
            const uint64_t off = L::sharedIndex + i * L::indexStride;
            Fence<HardEvent::V_MTE3>();
            DataCopy(Gm(rank_, off), ub_[indexUb], groups * 2048U);
            DataCopy(Gm(rank_, off + 65536U), ub_[bitsUb], groups * 64U);
        }
        Publish(rank_, L::indexReady + i * 32U, groups);
    }
    __aicore__ inline void Assist(uint32_t i)
    {
        const uint32_t lane = i & 7U;
        if (!lane) return;
        const uint32_t groups = Observed(L::indexReady + lane * 32U, trace::helper_wait_ticks);
        const uint32_t first = 3U + i / 8U;
        if (first >= groups) return;
        p_->Mark(trace::helper_begin);
        const uint64_t off = L::sharedIndex + lane * L::indexStride;
        const uint32_t tasks = (groups - first + 2U) / 3U;
        DataCopy(ub_[indexUb + first * 2048U], Gm(rank_, off + first * 2048U),
                 DataCopyParams{uint16_t(tasks), 64U, 128U, 128U});
        DataCopy(ub_[bitsUb + first * 64U], Gm(rank_, off + 65536U + first * 64U),
                 DataCopyParams{uint16_t(tasks), 2U, 4U, 4U});
        Fence<HardEvent::MTE2_S>();
        const uint32_t peer = Peer(i);
        for (uint32_t g = first; g < groups; g += 3U) {
            DenseSize submitted;
            if (g == 3U)
                for (uint32_t w = 0U; w < 4U; ++w) Bits(g).SetValue(w, 0ULL);
            const auto packed = EncodeGroup(peer, g, 0U, submitted);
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
        const uint64_t before = p_->Clock();
        Fence<HardEvent::MTE3_S>();
        p_->Elapsed(trace::stage_fence_ticks, before);
        if (packed.rows) {
            QueueData(peer, Rx(rank_, g) + submitted, local + Tx(peer, g) + submitted,
                      packed.Bytes() - submitted, state, pending);
            QueueData(peer, rx, local + tx, packed.MapBytes(), state, pending);
        }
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
                    auto* source = expert_ + uint64_t(row) * L::raw;
                    const uint64_t off = L::member + Key(g, pos) * L::raw;
                    QueueData(peer, off, source, L::raw, state, pending);
                }
            }
        }
        const uint32_t bytes = packed.Bytes() + (n - packed.rows) * L::raw + packed.MapBytes() +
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
        WaveEnd(prof::member_seen0, g >> 2U);
    }
#endif

    __aicore__ inline void Scatter(uint32_t rows, uint32_t i)
    {
        const uint32_t peer = Peer(i);
#if defined(DEEPEP_EP32_UDMA)
        const bool udma = rows >= 2048U;
        const bool team = udma && GetBlockNum() == 56U;
        if (team && i >= lanes) {
            Assist(i - lanes);
            return;
        }
#else
        constexpr bool udma = false, team = false;
#endif
        const uint32_t shards = team ? 1U : (GetBlockNum() - groupCores + 7U - (i & 7U)) / lanes;
        BuildIndex(rows, i, shards);
        p_->Mark(trace::index_end);
#if defined(DEEPEP_EP32_UDMA)
        if (team && peer != rank_) ShareIndex(i);
#endif
        bool posted = false;
        for (uint32_t g = i / 8U; g < L::groups; g += shards) {
            auto bits = Bits(g);
            uint32_t n = 0U;
            for (uint32_t w = 0; w < 8U; ++w) {
                uint64_t active = bits.GetValue(w);
                if (!active) continue;
                if (peer == rank_ || (g < 4U && w < 4U)) {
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
#if defined(DEEPEP_EP32_UDMA)
                if (udma) {
                    SendGroup(peer, g, n, team && g >= 3U && g % 3U != 2U);
                    posted = true;
                    continue;
                }
#endif
                SendFrames(peer, g, n);
            }
        }
        ReleaseSlots();
#if defined(DEEPEP_EP32_UDMA)
        if (posted && udma) {
            p_->First(prof::direct_ready_first);
            const uint64_t start = p_->Clock();
            aclshmemx_udma_qp_quiet(peer, Queue());
            p_->Elapsed(prof::udma_quiet_ticks, start);
            p_->Add(prof::udma_quiets);
            p_->Last(prof::direct_ready_last);
        }
#endif
    }
    // Detect a short input on device from the actual source tokens. An
    // underloaded expert rank can still receive a late token from a long rank.
    __aicore__ inline bool ShortRows(uint32_t rows, uint32_t i, uint32_t senders)
    {
        if (rows > 384U) return false;
        GlobalTensor<int32_t> triples;
        triples.SetGlobalBuffer(reinterpret_cast<__gm__ int32_t*>(triples_));
        auto table = ub_[tableUb].template ReinterpretCast<int32_t>();
        DataCopyPad(table, triples, {1U, rows * 12U, 0U, 0U, 0U}, {false, 0U, 0U, 0});
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<ShortRange>(dim3(32), reinterpret_cast<__ubuf__ const int32_t*>(table.GetPhyAddr()),
                                reinterpret_cast<__ubuf__ uint32_t*>(status_.GetPhyAddr()), rows);
        Fence<HardEvent::V_S>();
        if (status_.GetValue(0)) return false;
        const auto part = wire::Producer(rows, i, senders);
        for (uint32_t r = part.begin; r < part.end; ++r) {
            const uint32_t src = table.GetValue(3U * r);
            Direct(wire::Owner(rank_, src), L::Slot(wire::Role(rank_, src), table.GetValue(3U * r + 1U),
                                                   table.GetValue(3U * r + 2U)), r);
        }
        return true;
    }
    __aicore__ inline void SendRows(uint32_t limit)
    {
        const uint32_t rows = ExpertRows();
        if (rows > limit) { Trap(); return; }
        p_->Set(prof::total_rows, rows);
        p_->Mark(prof::push_begin);
        const uint32_t senders = GetBlockNum() - groupCores, i = GetBlockIdx() - groupCores;
        if (rows && !ShortRows(rows, i, senders)) {
            // With 56 AIVs, 3 shards each own 3 FM, 4 Clos and one
            // local-index worker. Shards rotate by (wave, source half).
            for (uint32_t task = i; task < 8U || task == i; task += senders) Scatter(rows, task);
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
        const auto lane = wire::SourceLane(bs_, q_);
        const uint32_t n = lane.count;
        const uint32_t block = lane.step ? 1U : 8U;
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
            DataCopy(Gm(rank_, Routes(0)), routes_, n * 64U);
        }
        Publish(rank_, RouteFlag(0), bs_);
        p_->Mark(trace::routed);
        Fence<HardEvent::MTE3_S>();
        if (n) Post(Routes(0), Routes(2), n * 64U);
        Post(RouteFlag(0), RouteFlag(2), 32U);
        p_->Mark(prof::route_post);
        ForwardRoutes(1U, n);
    }
    __aicore__ inline void ForwardRoutes(uint32_t targetRole, uint32_t n)
    {
        if (n) DataCopy(Gm(rank_ ^ 8U, Routes(targetRole)), routes_, n * 64U);
        Publish(rank_ ^ 8U, RouteFlag(targetRole), targetRole == 1U ? bs_ : activeBs_);
        p_->Add(prof::clos_bytes, n * 64U + 32U);
    }
    __aicore__ inline uint32_t ReadRoutes(uint32_t role)
    {
        activeBs_ = Observed(RouteFlag(role), prof::route_wait_ticks);
        lane_ = wire::SourceLane(activeBs_, q_);
        width_ = h / lane_.slices;
        const uint32_t n = lane_.count;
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
    // One source half per reducer. Keep its eight peer masks outside all
    // four input pairs and outside the return queue scratch.
    uint32_t loaded_ = 0U, encoded_ = 0U, wave_ = UINT32_MAX, halfReady_ = 0U, halfPacked_ = 0U;
    uint64_t directReady_ = 0U;
    uint32_t frames_ = 0U, prefixes_ = 0U, extended_ = 0U;
    __aicore__ inline void StartWave(uint32_t j)
    {
        if (wave_ != j / 8U) {
            wave_ = j / 8U;
            loaded_ = encoded_ = halfReady_ = halfPacked_ = 0U;
            directReady_ = 0U;
            frames_ = prefixes_ = extended_ = 0U;
        }
    }
    __aicore__ inline uint32_t Producer(uint32_t j, uint32_t k)
    {
        const uint32_t peers = routes_.template ReinterpretCast<uint32_t>().GetValue(j * 16U + 9U);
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
    __aicore__ inline void LoadFormats(uint32_t p, uint64_t tag, uint32_t packed)
    {
        // An all-raw group only publishes its epoch and count. Do not read
        // a bitmap left by a previous use of this bank.
        if (packed == framed) frames_ |= 1U << p;
        else if (packed) {
            if (packed > 64U) extended_ |= 1U << p;
            DataCopy(ub_[rxMaps + p * signalOffset], Gm(rank_, tag), packed);
            Fence<HardEvent::MTE2_S>();
            encoded_ |= 1U << p;
        }
        loaded_ |= 1U << p;
    }
    static constexpr uint32_t flagScratch = formatUb + 1024U;
    __aicore__ inline bool FrameReady(uint32_t slot, uint32_t i)
    {
        if (directReady_ & (1ULL << i)) return true;
        const uint64_t start = p_->Clock();
        auto marks = ub_[flagScratch];
        const uint64_t at = L::frames + uint64_t(slot) * L::frameStride;
        DataCopy(marks, Gm(rank_, at + 480U), DataCopyParams{17U, 1U, 15U, 0U});
        Fence<HardEvent::MTE2_V>();
        asc_vf_call<FrameMask>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(marks.GetPhyAddr()), epoch_);
        Fence<HardEvent::V_S>();
        const uint32_t n = marks.template ReinterpretCast<uint32_t>().GetValue(0);
        p_->Elapsed(prof::member_poll_ticks, start);
        if (!n) return false;
        LocalRows().SetValue(i, n);
        directReady_ |= 1ULL << i;
        return true;
    }
    __aicore__ inline bool SlotReady(uint32_t role, uint32_t j, uint32_t k)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k), bit = 1U << p, i = (j & 7U) * 8U + k;
        if (p == (rank_ & 7U) || t < 32U) {
            if (directReady_ & (1ULL << i)) return true;
            if (!Probe(L::memberFlag + slot * 32U, prof::member_poll_ticks)) return false;
            LocalRows().SetValue(i, status_.GetValue(2));
            directReady_ |= 1ULL << i;
            return true;
        }
        if (!(loaded_ & bit)) {
            const uint32_t group = L::Group(role, t);
            const uint64_t tag = RxTag(p, group);
            if (Probe(tag + signalOffset, prof::member_poll_ticks)) {
                LoadFormats(p, tag, status_.GetValue(2));
            } else {
                // Only a set bit proves the row belongs to this prefix.
                // Its index cannot change when the sorted tail is appended.
                if (group < 3U) return false;
                if (!(prefixes_ & bit)) {
                    if (!Probe(tag + prefixOffset + signalOffset, prof::member_poll_ticks)) return false;
                    LoadFormats(p, tag + prefixOffset, status_.GetValue(2));
                    loaded_ &= ~bit;
                    prefixes_ |= bit;
                }
                return ub_[rxMaps + p * signalOffset].template ReinterpretCast<uint64_t>()
                           .GetValue((t >> 3U) & 7U) & (1ULL << (slot & 63U));
            }
        }
        return !(frames_ & bit) || FrameReady(slot, i);
    }
    __aicore__ inline uint32_t Prefix(uint32_t role, uint32_t j, uint32_t mask)
    {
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
    __aicore__ inline bool Ready(uint32_t role, uint32_t j)
    {
        const uint32_t mask = Mask(j, role) & ~(j == heldRow_ ? heldMask_ : 0U);
        return Prefix(role, j, mask) == mask && (role != 2U || !Mask(j, 3U) || HalfReady(role, j));
    }
    __aicore__ inline uint32_t Pick(uint32_t role, uint32_t first, uint32_t pending)
    {
        if (lane_.step || Single(pending)) return first + uint32_t(__builtin_ctz(pending));
        for (;;) {
            uint32_t best = UINT32_MAX, take = 0U;
            for (uint32_t todo = pending; todo; todo &= todo - 1U) {
                const uint32_t j = first + uint32_t(__builtin_ctz(todo));
                const uint32_t own = Mask(j, role);
                const uint32_t mask = own & ~(j == heldRow_ ? heldMask_ : 0U);
                const uint32_t prefix = Prefix(role, j, mask);
                if (prefix == mask && (role != 2U || !Mask(j, 3U) || HalfReady(role, j))) return j;
                if (prefix && !take && (!heldMask_ || heldRow_ == j)) {
                    best = j;
                    take = prefix;
                }
            }
            // No complete row is available. Accumulate an ordered K prefix
            // and keep it across other ready tokens in a separate FP32 bank.
            if (take) {
                sum_ = ub_[81920U].template ReinterpretCast<float>();
                const bool fresh = !heldMask_;
                heldRow_ = best;
                heldMask_ |= take;
                ReduceHalf(role, best, take, fresh);
                p_->Add(trace::incremental);
            }
        }
    }
    __aicore__ inline uint32_t Before(LocalTensor<uint64_t> mask, uint32_t word, uint64_t mark)
    {
        uint32_t count = __builtin_popcountll(mask.GetValue(word) & (mark - 1ULL));
        for (uint32_t w = 0; w < word; ++w) count += uint32_t(__builtin_popcountll(mask.GetValue(w)));
        return count;
    }
    __aicore__ inline uint32_t LoadMember(uint32_t role, uint32_t j, uint32_t k, LocalTensor<uint8_t> out)
    {
        const uint32_t t = lane_.token(j), slot = L::Slot(role, t, k);
        const uint32_t p = Producer(j, k);
        uint32_t packed = 0U;
        if (p == (rank_ & 7U) || t < 32U) {
            const uint32_t i = (j & 7U) * 8U + k;
            const uint32_t format = (directReady_ & (1ULL << i)) ? LocalRows().GetValue(i) :
                Observed(L::memberFlag + slot * 32U, prof::member_poll_ticks);
            const uint32_t offset = lane_.part * width_ * 2U;
            if (p == (rank_ & 7U)) {
                DataCopy(out, UbxTransport::Tensor(expert_ + uint64_t(format - firstLocal) * L::raw + offset), width_ * 2U);
                p_->Add(prof::local_mte_bytes, width_ * 2U);
            } else {
                DataCopy(out, Gm(rank_, L::member + slot * L::raw + offset), width_ * 2U);
            }
        } else {
            const uint32_t group = L::Group(role, t), word = (t >> 3U) & 7U;
            auto cache = ub_[rxMaps + p * signalOffset];
            const uint64_t mark = 1ULL << (slot & 63U);
            auto mask = cache.template ReinterpretCast<uint64_t>();
            if (!(loaded_ & (1U << p))) {
                if (!((prefixes_ & (1U << p)) && (mask.GetValue(word) & mark))) {
                    while (!SlotReady(role, j, k)) {}
                }
                if (!(loaded_ & (1U << p))) p_->Add(GetBlockIdx() >= groupCores ? prof::half_sent0 : trace::prefix_used);
            }
            if (frames_ & (1U << p)) {
                const uint32_t i = (j & 7U) * 8U + k;
                while (!FrameReady(slot, i)) {}
                const uint32_t n = LocalRows().GetValue(i);
                const uint64_t at = L::frames + uint64_t(slot) * L::frameStride;
                packed = n == 17U ? 0U : n;
                DataCopy(out, Gm(rank_, at), packed ? n * 512U : L::raw);
                auto last = packed ? out[(n - 1U) * 512U] : ub_[flagScratch];
                if (!packed) DataCopy(last, Gm(rank_, at + L::raw), 512U);
                Fence<HardEvent::MTE2_V>();
                asc_vf_call<UnstampFrames>(dim3(32), reinterpret_cast<__ubuf__ uint32_t*>(out.GetPhyAddr()),
                                            reinterpret_cast<__ubuf__ const uint32_t*>(last.GetPhyAddr()), n);
                Fence<HardEvent::V_MTE2>();
                p_->Add(GetBlockIdx() >= groupCores ? prof::half_sent1 : trace::frame_rows);
            } else {
                const uint64_t flags = (encoded_ & (1U << p)) ? mask.GetValue(word) : 0ULL;
                if (flags & mark) {
                    uint32_t offset = Before(mask, word, mark) * 12U;
                    packed = 12U;
                    if (extended_ & (1U << p)) {
                        offset += Before(mask[8U], word, mark) + 2U * Before(mask[16U], word, mark);
                        packed += uint32_t((mask.GetValue(word + 8U) & mark) != 0U) +
                                  2U * uint32_t((mask.GetValue(word + 16U) & mark) != 0U);
                    }
                    DataCopy(out, Gm(rank_, Rx(p, group) + offset * 512U), packed * 512U);
                } else {
                    DataCopy(out, Gm(rank_, L::member + slot * L::raw), L::raw);
                }
            }
        }
        if constexpr (Profile) {
            if (GetBlockIdx() >= groupCores) WaveEnd(prof::subtotal_post0, t / 64U);
            else WaveEnd(prof::member_seen0, t / 64U);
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
            // Pair four can alias the saved prefix. A long reduction
            // alongside a held row needs to recycle slot zero.
            const bool recycle = pair == 3U && (heldMask_ || !first);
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
        const bool held = heldRow_ == j;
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
    __aicore__ inline uint32_t PackSum(bool compress, LocalTensor<uint8_t> raw, LocalTensor<uint8_t> packet)
    {
        PipeBarrier<PIPE_V>();
        Cast(raw.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
        uint32_t packed = 0U;
        if (compress) {
            PipeBarrier<PIPE_V>();
            packed = Encode(raw, packet);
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
            packed = PackSum(activeBs_ > 32U, data, RunPacket(pos));
            if (packed) data = RunPacket(pos);
            p_->Add(packed ? trace::half_packed : trace::half_raw);
            p_->Add(trace::half_multi_bytes, packed ? packed * 512U : width_ * 2U);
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
        p_->Add(prof::partial_tokens);
        p_->Add(prof::clos_bytes, bytes + 32U);
        return bytes;
    }
    __aicore__ inline void RelayHalf(uint32_t role)
    {
        const uint32_t n = ReadRoutes(role);
        p_->Mark(prof::partial_begin);
#if defined(DEEPEP_EP32_UDMA)
        // QP 0..7 carry member rows, 8..23 carry the two sets of subtotals.
        const bool queue = GetBlockNum() == 56U && activeBs_ >= 256U;
        const uint32_t peer = rank_ ^ 8U;
#else
        constexpr bool queue = false;
#endif
        bool posted = false;
        for (uint32_t first = 0; first < n; first += 8U) {
            StartWave(first);
            uint32_t pending = 0U;
            for (uint32_t i = 0; i < 8U && first + i < n; ++i)
                if (Mask(first + i, role)) pending |= 1U << i;
            while (pending) {
                const uint32_t j = Pick(role, first, pending);
                const uint32_t key = HalfKey(role, j), offset = key * L::raw;
                uint32_t r = j, bytes = 0U;
                do {
                    bytes += StageHalf(role, r, r - j, offset + bytes, queue);
                    pending &= ~(1U << (r & 7U));
                    ++r;
                } while (queue && posted && r - j < 3U && r < first + 8U &&
                         (pending & (1U << (r & 7U))) && Ready(role, r));
#if defined(DEEPEP_EP32_UDMA)
                if (queue) {
                    const uint32_t marks = (r - j) * 32U;
                    Fence<HardEvent::S_MTE3>();
                    DataCopy(Gm(rank_, L::halfTxFlag + key * 32U), tag_.template ReinterpretCast<uint8_t>(), marks);
                    const uint64_t start = p_->Clock();
                    Fence<HardEvent::MTE3_S>();
                    p_->Elapsed(trace::stage_fence_ticks, start);
                    aclshmemx_submit_state_t state{};
                    uint32_t count = 0U;
                    QueueData(peer, L::halfData + offset, args_->peerMems[rank_] + bank_ + L::halfTx + offset,
                              bytes, state, count);
                    Signal(peer, L::halfTxFlag + key * 32U, L::halfFlag + key * 32U, marks, state);
                    p_->Add(prof::udma_rows, r - j);
                    p_->Add(prof::udma_bytes, bytes + marks);
                    if (r - j > 1U) p_->Add(prof::merged_returns);
                    posted = true;
                }
#endif
                WaveEnd(prof::half_sent0, j / 8U);
                p_->First(prof::partial_first_token);
                p_->Last(prof::partial_last_token);
            }
        }
#if defined(DEEPEP_EP32_UDMA)
        if (posted) {
            p_->First(prof::direct_ready_first);
            const uint64_t start = p_->Clock();
            aclshmemx_udma_qp_quiet(peer, Queue());
            p_->Elapsed(prof::udma_quiet_ticks, start);
            p_->Add(prof::udma_quiets);
            p_->Last(prof::direct_ready_last);
        }
#endif
        Fence<HardEvent::MTE3_S>();
        p_->Mark(prof::partial_end);
    }
    __aicore__ inline uint32_t LoadHalf(uint32_t role, uint32_t j, LocalTensor<uint8_t> out)
    {
        while (!HalfReady(role, j)) {}
        const uint32_t packed = (halfPacked_ >> (4U * (j & 7U))) & 15U;
        const uint32_t offset = HalfOffsets().GetValue(j & 7U);
        WaveEnd(prof::half_seen0, j / 8U);
        DataCopy(out, Gm(rank_, L::halfData + offset), packed ? packed * 512U : width_ * 2U);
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
    __aicore__ inline uint32_t StageReturn(uint32_t j, uint32_t pos, uint64_t dst, uint32_t& formats)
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
            Fence<HardEvent::MTE2_MTE3>();
        } else {
            ReduceHost(2U, j, own, other);
            packed = PackSum(activeBs_ > 64U, data, packet);
            if (packed) data = packet;
        }
        const uint32_t bytes = packed ? packed * 512U : width_ * 2U;
        // A run contains at most three contiguous rows. Zero is absent,
        // 1 means raw and 12..15 are the encoded lengths in full frames.
        formats |= wire::RunField(j, packed);
        DataCopy(Gm(rank_, dst), data, bytes);
        p_->Add(packed ? prof::packed_returns : prof::raw_returns);
        p_->Add(trace::returns_bytes, bytes);
        return bytes;
    }
    // SHMEM reserves 64 + 128 * 2 bytes for a two-operation batch. Each
    // descriptor pair, source and tag stays private until this QP's Quiet.
    __aicore__ inline void PostRun(uint32_t off, uint32_t tag, uint32_t bytes, uint32_t formats)
    {
        const uint32_t peer = rank_ ^ 16U;
        auto* local = args_->peerMems[rank_] + bank_;
        auto* work = Ptr(scratch_[issued_]);
        issued_ += 320U;
        auto marker = ub_[formatUb + 768U].template ReinterpretCast<uint32_t>();
        marker.SetValue(0, epoch_);
        marker.SetValue(1, ~epoch_);
        marker.SetValue(2, formats);
        Fence<HardEvent::S_MTE3>();
        DataCopy(Gm(rank_, L::txFlag + tag), ub_[formatUb + 768U], 32U);
        aclshmemx_submit_state_t batch{};
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rx + off),
            local + L::tx + off, work, bytes, peer, q_, 7U, aclshmemx_defer_t(batch));
        // Only submit after the payload and its marker are visible in GM.
        // HNS 1825 executes both ordered writes on this same physical SQ.
        Fence<HardEvent::MTE3_S>();
        aclshmemx_roce_qp_put_nbi(UbxTransport::RemoteAddress(args_, peer, bank_ + L::rxFlag + tag),
            local + L::txFlag + tag, work, 32U, peer, q_, 7U, aclshmemx_submit_t(batch));
        p_->Last(prof::last_wqe);
        p_->Add(prof::cross_host_rdma_bytes, bytes + 32U);
        p_->Add(prof::rdma_packets, 2U);
    }
    __aicore__ inline void CrossHost()
    {
        PublishRoutes();
        const uint32_t n = ReadRoutes(2U);
        ForwardRoutes(3U, n);
        uint32_t runLimit = 1U;
        p_->Mark(prof::partial_begin);
        for (uint32_t first = 0; first < n; first += 8U) {
            StartWave(first);
            uint32_t pending = 0U;
            for (uint32_t i = 0; i < 8U && first + i < n; ++i)
                if (Mask(first + i, 2U) | Mask(first + i, 3U)) pending |= 1U << i;
            while (pending) {
                const uint32_t j = Pick(2U, first, pending);
                const uint32_t off = lane_.index(j) * width_ * 2U, tag = lane_.index(j) * 32U;
                uint32_t formats = 0U, bytes = 0U, r = j;
                // Extend only across adjacent ready rows. A hole or pending
                // dependency immediately releases this run to the paired QP.
                do {
                    bytes += StageReturn(r, r - j, L::tx + off + bytes, formats);
                    pending &= ~(1U << (r & 7U));
                    ++r;
                } while (r - j < runLimit && !lane_.step && r < first + 8U && (pending & (1U << (r & 7U))) && Ready(2U, r));
                if (r > j + 1U) p_->Add(prof::merged_returns);
                PostRun(off, tag, bytes, formats);
                runLimit = 3U;
                WaveEnd(prof::subtotal_post0, first / 8U);
                p_->First(prof::partial_send_first);
                p_->Last(prof::partial_send_last);
            }
        }
        p_->Mark(prof::partial_end);
        p_->Mark(prof::quiet_begin);
        UbxTransport::Quiet(rank_ ^ 16U, scratch_[issued_]);
        p_->Mark(prof::quiet_end);
    }
    // The head of a return describes up to three adjacent rows. Only read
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
        const uint32_t step = lane_.step ? lane_.step : 1U;
        Fence<HardEvent::S_MTE2>();
        DataCopy(ub_[flagScratch], Gm(rank_, L::rxFlag + lane_.index(first) * 32U),
                 DataCopyParams{uint16_t(count), 1U, uint16_t(step - 1U), 0U});
        Fence<HardEvent::MTE2_S>();
        for (uint32_t i = 0; i < count; ++i) {
            if (wire::RunFormat(runs.formats, i)) continue;
            if (record.GetValue(i * 8U) != epoch_ || record.GetValue(i * 8U + 1U) != ~epoch_) continue;
            const uint32_t formats = record.GetValue(i * 8U + 2U);
            uint32_t cursor = lane_.index(first + i) * width_ * 2U;
            runs.formats |= formats;
            for (uint32_t j = i; j < count; ++j) {
                const uint32_t f = wire::RunFormat(formats, j);
                if (!f) break;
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
    __aicore__ inline void Start(Work& row, uint32_t j)
    {
        row.j = j;
        row.remaining = Mask(j, 0U);
        row.other = Mask(j, 1U);
    }
    __aicore__ inline bool Advance(Work& row, uint32_t slot, const Returns& runs)
    {
        const uint32_t j = row.j, i = j & 7U;
        const uint32_t own = Mask(j, 0U), other = Mask(j, 1U), remote = Mask(j, 2U) | Mask(j, 3U);
        const uint32_t format = wire::RunFormat(runs.formats, i);
        sum_ = ub_[slot ? 98304U : 34816U].template ReinterpretCast<float>();
        if (row.remaining) {
            const uint32_t ready = Prefix(0U, j, row.remaining);
            if (!ready) return false;
            p_->First(trace::local_early);
            if (slot) p_->First(trace::second_slot);
            ReduceHalf(0U, j, ready, row.remaining == own);
            row.remaining ^= ready;
            if (remote && !format) p_->Add(trace::advance, __builtin_popcount(ready));
            if (row.remaining) return false;
        }
        if (row.other) {
            if (!HalfReady(0U, j)) return false;
            const bool packed = LoadHalf(0U, j, a_);
            Fence<HardEvent::MTE2_V>();
            if (Single(other)) Fold(a_, !own, packed, Weight(j, __builtin_ctz(other)));
            else FoldSubtotal(!own, packed);
            Fence<HardEvent::V_MTE2>();
            row.other = 0U;
        }
        if (remote) {
            if (!format) return false;
            DataCopy(a_, Gm(rank_, L::rx + runs.offset[i]), wire::RowBytes(format, width_));
            Fence<HardEvent::MTE2_V>();
            if (Single(remote)) Fold(a_, !(own | other), format != 1U, Weight(j, __builtin_ctz(remote)));
            else FoldSubtotal(!(own | other), format != 1U);
            Fence<HardEvent::V_MTE2>();
        } else if (!(own | other)) Duplicate(sum_, 0.0f, width_);
        return true;
    }
    __aicore__ inline void Final(uint32_t worker)
    {
        const uint32_t waves = (bs_ + 63U) / 64U, helpers = (GetBlockNum() - groupCores) / lanes;
        const uint32_t firstHelper = (waves + 1U) / 2U;
        if (worker > waves - firstHelper) return;
        const uint32_t n = ReadRoutes(0U);
        p_->Mark(prof::source_begin);
        uint32_t busy = 0U;
        for (uint32_t first = 0; first < n; first += 8U) {
            if (wire::FinalOwner(first / 8U, waves, helpers) != worker) continue;
            StartWave(first);
            const uint32_t count = n - first < 8U ? n - first : 8U;
            Returns runs;
            Work work[2];
            const uint32_t depth = count < 2U ? 1U : 2U;
            uint32_t live = (1U << depth) - 1U, next = first + depth;
            for (uint32_t i = 0; i < depth; ++i) Start(work[i], first + i);
            bool refresh = false;
            for (uint32_t j = first; j < first + count && !refresh; ++j)
                refresh = (Mask(j, 2U) | Mask(j, 3U)) != 0U;
            while (live) {
                if (refresh) ObserveRuns(runs, first, count);
                refresh = false;
                for (uint32_t todo = live; todo; todo &= todo - 1U) {
                    const uint32_t s = __builtin_ctz(todo), j = work[s].j;
                    const bool missing = !wire::RunFormat(runs.formats, j) &&
                                         (Mask(j, 2U) | Mask(j, 3U));
                    refresh |= missing;
                    if (!Advance(work[s], s, runs)) continue;
                    auto result = ub_[s ? 114688U : 55296U];
                    PipeBarrier<PIPE_V>();
                    if (busy & (1U << s)) WaitFlag<HardEvent::MTE3_V>(s);
                    Cast(result.template ReinterpretCast<bfloat16_t>(), sum_, RoundMode::CAST_RINT, width_);
                    Fence<HardEvent::V_MTE3>();
                    DataCopy(UbxTransport::Tensor(output_ + lane_.index(j) * width_ * 2U), result, width_ * 2U);
                    SetFlag<HardEvent::MTE3_V>(s);
                    busy |= 1U << s;
                    WaveEnd(prof::final_end0, first / 8U);
                    p_->First(prof::final_first_token);
                    p_->Last(prof::final_last_token);
                    p_->Add(prof::final_tokens);
                    if (next < first + count) Start(work[s], next++);
                    else live &= ~(1U << s);
                }
            }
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
        }
        else if (core < 2U * lanes) RelayHalf(3U);
        else if (core < 3U * lanes) RelayHalf(1U);
        else if (core < groupCores) Final(0U);
        else {
            SendRows(limit);
            const uint32_t groups = (GetBlockNum() - groupCores) / lanes;
            const uint32_t group = (core - groupCores) / lanes;
            if (group < groups) Final(group ? group : groups);
        }
    }
};
}  // namespace UbxCombine::Ep32
