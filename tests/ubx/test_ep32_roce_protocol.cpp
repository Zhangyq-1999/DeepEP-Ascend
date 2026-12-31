// CPU-only regression of the same layout/partition/route helper used by kernels.
// Does not emulate Ascend vector intrinsics, DMA/cache semantics or NIC CQ.
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include "ubx/kernels/combine_layout.h"
#include "ubx/v2.hpp"
#include "ubx/kernels/ep_memory_server_dedup_combine_tiling.h"
#include "ubx/kernels/combine_profile_layout.h"
#include <cassert>
#include <array>
#include <cstring>
#include <iostream>
#include <random>
#include <vector>

using namespace deep_ep;
using namespace deep_ep::ep32_roce;

// Scalar model of the EP16 palette + low-byte + three bitplanes + literal
// residual contract; not a substitute for testing the device codec.
static void codecModel(const std::vector<uint16_t>& raw, bool expectPacked) {
    constexpr unsigned n=bf16Hidden, groups=n/256, plane=groups*32, palette=n+plane*3, body=palette+8+groups*4;
    std::vector<uint8_t> packed(body+n+256, 0), decoded;
    auto setbit = [&](unsigned p,unsigned i,bool v) { if(v) packed[n+p*plane+i/8]|=uint8_t(1u<<(i%8)); };
    std::array<unsigned,128> hist{};
    hist.fill(1);
    for(unsigned i=0;i<512;++i) ++hist[(raw[i]>>8)&127];
    for(unsigned i=0;i<3;++i) {
        unsigned mode=0;
        for(unsigned j=1;j<128;++j) if(hist[j]>hist[mode]) mode=j;
        packed[palette+i]=mode;
        hist[mode]=0;
    }
    unsigned literals=0;
    for(unsigned i=0;i<n;++i) {
        auto high=unsigned(raw[i]>>8), sign=high>>7, mag=high&127;
        bool lo=mag!=packed[palette] && mag!=packed[palette+2];
        bool hi=mag!=packed[palette] && mag!=packed[palette+1];
        bool miss=lo && hi;
        packed[i]=uint8_t(raw[i]);
        setbit(0,i,sign||miss);setbit(1,i,lo);setbit(2,i,hi);
        if(miss) packed[body+literals++]=uint8_t(high);
    }
    bool fits=literals<=shortBytes-body;
    assert(fits==expectPacked);
    if(!fits) return; // raw fallback must preserve all bits
    auto bit=[&](unsigned p,unsigned i){return (packed[n+p*plane+i/8]>>(i%8))&1U;};
    unsigned r=0;
    for(unsigned i=0;i<n;++i) {
        unsigned neg=bit(0,i), l=bit(1,i), h=bit(2,i);
        unsigned high=(neg&&l&&h)?packed[body+r++]:(packed[palette+l+2*h]|(neg<<7));
        assert(uint16_t(packed[i] | high<<8)==raw[i]);
    }
    assert(r==literals);
}
static void returnSchedule() {
    // Verify that send reordering preserves bucket ownership, especially
    // the partial last wave and sparse rows on a shorter paired source.
    unsigned visited = 0U;
    for (unsigned step = 0; step < ReduceLayout::groups; ++step) {
        unsigned g = MemberOrder(step);
        assert(g < 32 && !(visited & (1U << g)));
        visited |= 1U << g;
        constexpr unsigned order[] = {0,4,2,8,6,12,10,16,14,20,18,24,22,28,26,30};
        assert(g == order[step / 2] + step % 2);
    }
    assert(visited == UINT32_MAX);
    // Complete, exclusive ownership. For relay and owner rows in
    // waves 1..7 there is no inline encode on the queue owner.
    constexpr auto a = EncoderBuckets(0), b = EncoderBuckets(1), sq = EncoderBuckets(2);
    static_assert(!(a & b) && !((a | b) & sq));
    static_assert((a | b | sq) == (UINT32_MAX << 3));
    // Ordered delivery is a property of the group, even if this peer
    // runs a smaller team or a helper has to return an uncompressed row.
    for (unsigned group = 0; group < 32; ++group) {
        assert(Assisted(group) == bool((a | b) & (1U << group)));
        assert(!Assisted(group) || !(sq & (1U << group)));
        assert(OrderedDense(group) == (Assisted(group) && !RemoteFrames(group)));
        if (group >= 4 && !(group & 2)) {
            assert(Assisted(group) && RemoteFrames(group) && !OrderedDense(group));
        }
    }
    // Reusing a fresh snapshot must consume exactly the K prefix that
    // a scalar walk could consume. Do not skip over a missing member.
    for (unsigned slots = 0; slots < 256; ++slots) {
        for (unsigned arrived = 0; arrived < 256; ++arrived) {
            unsigned expected = 0;
            for (unsigned bits = slots; bits; bits &= bits - 1U) {
                const unsigned bit = bits & (0U - bits);
                if (!(arrived & bit)) break;
                expected |= bit;
            }
            assert(ReadyPrefix(slots, arrived) == expected);
        }
    }
    for (unsigned wave=1; wave<8; ++wave) {
        assert((a >> (4*wave) & 3U) == 1U);
        assert((b >> (4*wave) & 3U) == 2U);
    }
    for (unsigned g=3; g<32; ++g)
        if (g & 2U) assert((EncoderBuckets(g % 3) & (1U << g)) != 0U);
    for (uint32_t e : {0U, 1U, 65535U, 65536U, 0x98765432U, UINT32_MAX}) {
        const uint32_t lo = GenerationWord(e), hi = GenerationWord(e >> 16U);
        assert(CurrentStripe(lo, hi, e));
        assert(!CurrentStripe(lo, hi, e ^ 1U));
        assert(!CurrentStripe(lo, hi, e ^ 65536U));
        assert(!CurrentStripe(0, 0, e));
        float a, b;
        std::memcpy(&a, &lo, sizeof(a));
        std::memcpy(&b, &hi, sizeof(b));
        assert((2.5f + a - a + b - b + 6.0f) == 8.5f);
    }
    for (unsigned bs = 1; bs <= 512; ++bs) {
        for (unsigned q = 0; q < 8; ++q) {
            const auto n = SourceLane(bs, q).count;
            for (unsigned j = 0; j < n; ++j) {
                unsigned assigned = 0;
                for (unsigned team = 0; team < 2; ++team)
                    assigned += (LocalRelayRows(team, bs) >> j) & 1U;
                assert(assigned == 1);
                if (bs > 32U) continue;
                for (bool compact : {false, true}) {
                    if (compact && bs > 16U) continue;
                    unsigned writers = 0;
                    for (unsigned team = 0; team < 7; ++team)
                        writers += OutputRow(team, compact) == j;
                    assert(writers == 1);
                }
            }
            uint64_t claimed = 0;
            for (unsigned job = 0; OutputStart(job) < n; ++job) {
                const unsigned start = OutputStart(job);
                const uint64_t bits = uint64_t(OutputMask(start)) << (start & ~7U);
                assert(!(bits & claimed) && !(start & 1U));
                assert((bits & 0x5555555555555555ULL) * 3U == bits);
                claimed |= bits;
            }
            const uint64_t live = n == 64U ? ~0ULL : (1ULL << n) - 1U;
            assert((claimed & live) == live);
        }
    }
    // Even and odd local relay waves stay whole. A run crossing a block
    // boundary would overlap the other relay's SQ reservation.
    assert((LocalRelayRows(0) | LocalRelayRows(1)) == ~0ULL);
    assert(!(LocalRelayRows(0) & LocalRelayRows(1)));
    for (unsigned wave = 0; wave < 8; ++wave)
        assert((LaneWave(wave) & LocalRelayRows(wave & 1U)) == LaneWave(wave));
    for (unsigned live = 1; live < 256; ++live) {
        uint64_t todo = 0, tried = 0, visitedWaves = 0;
        for (unsigned w = 0; w < 8; ++w)
            if (live & (1U << w)) todo |= 1ULL << (w * 8U + (w + live) % 8U);
        bool revisit = true;
        for (unsigned step = 0; step < 16; ++step) {
            if (!(todo & ~tried)) tried = 0;
            const unsigned w = __builtin_ctzll(todo & ~tried) / 8U;
            const unsigned oldest = __builtin_ctz(live);
            if (revisit) assert(w == oldest);
            revisit = w != oldest;
            visitedWaves |= 1U << w;
            tried = MissedWindow(todo, tried, 8U * w);
        }
        assert(visitedWaves == live);
    }
    // Both one-hop and paired returns keep their original slots even
    // when a higher token becomes ready before an earlier token.
    std::mt19937 rng(29);
    for (unsigned bs = 0; bs <= 512; ++bs) {
        std::array<bool, ReduceLayout::rows> slots{};
        for (unsigned q = 0; q < qps; ++q) {
            const auto lane = SourceLane(bs, q);
            for (unsigned j = 0; j < lane.count; ++j) {
                const auto at = lane.ReturnSlot(j);
                assert(at < slots.size() && !slots[at]);
                slots[at] = true;
                if (j % 8) assert(at == lane.ReturnSlot(j - 1U) + 1U);
                if (bs > 32 || lane.slices > 1) assert(at == lane.index(j));
            }
            uint64_t valid = lane.count == 64 ? ~0ULL : (1ULL << lane.count) - 1ULL;
            valid &= (uint64_t(rng()) << 32U) | rng();
            uint64_t seen = 0;
            uint64_t used = 0, coverage = 0, relayCoverage = 0;
            const auto live = lane.count == 64 ? ~0ULL : (1ULL << lane.count) - 1ULL;
            for (unsigned team = 0; team < 4; ++team) {
                const uint64_t assignment = ReturnRows(lane.count, team);
                const unsigned relay = RelayTeam(bs, team);
                const auto relayRows = ReturnRows(lane.count, relay) & live;
                assert((ReturnStart(lane.count, relay) < lane.count) == bool(relayRows));
                assert(!(relayCoverage & relayRows));
                relayCoverage |= relayRows;
                if (bs <= 2U * qps) assert(!(assignment & live) || !relayRows);
                else assert(relay == team);
                for (unsigned j = 0; j < lane.count; ++j) {
                    const bool mine = ((j & 7U) / (lane.count <= 4U ? 1U : 2U)) == team;
                    assert(mine == bool(assignment & (1ULL << j)));
                }
                assert(__builtin_popcountll(assignment) <= 16);
                assert(!(coverage & assignment));
                coverage |= assignment;
                const uint64_t group = valid & assignment;
                assert(!(seen & group));
                seen |= group;

                for (uint64_t todo = group; todo;) {
                    uint64_t ready = todo & ((uint64_t(rng()) << 32) | rng());
                    if (!ready) ready = todo;
                    const unsigned j = __builtin_ctzll(ready);
                    const auto slot = lane.ReturnSlot(j);
                    const auto token = lane.token(j);
                    assert(token < bs && !(used & (1ULL << j)));
                    assert(slot == (bs <= 32 ? (token & 7U) * 4U + token / 8U : token));
                    const unsigned frames = bs <= 32 ? 0U : 12U + rng() % 4U;
                    const auto format = RunFormat(RunField(j, frames), j);
                    assert(RowBytes(format, 4096) == (frames ? frames * 512U : 8192U));
                    used |= 1ULL << j;
                    todo &= ~(1ULL << j);
                }
            }
            assert(relayCoverage == live);
            assert(seen == valid && used == valid);
        }
    }
}

static void dispatchFolds() {
    for (unsigned cap = 1; cap <= 512; ++cap) {
        // Even a single local expert provides enough direct-index storage.
        assert(FoldLane(cap, 4, 0) <= 32U * cap * 8U * 2U * sizeof(int));
        for (unsigned n = 0; n <= cap; ++n) {
            unsigned seen = 0;
            for (unsigned q = 0; q < qps; ++q) {
                const auto stripe = Producer(n, q, qps);
                assert((stripe.begin < stripe.end) == (q < n));
                const auto lane = SourceLane(n, q);
                for (unsigned j = 0; j < lane.count; ++j) {
                    const unsigned token = lane.token(j), role = (n + q) % 4;
                    assert(token < n);
                    const auto offset = FoldRow(cap, role, n, token);
                    assert(offset == FoldLane(cap, role, q) + 40U * j);
                    assert(offset + 40U <= FoldLane(cap, role + 1, 0));
                    ++seen;
                }
            }
            assert(seen == n);
        }
    }
}

static void scheduling() {
    for (unsigned n : {8U, 16U, 24U, 28U}) {
        std::array<unsigned, 4 * qps> owners{};
        for (unsigned core = 0; core < n; ++core)
            for (unsigned task = core; task < 4 * qps; task += n) {
                const unsigned role = ExpandRole(task);
                assert(++owners.at(role * qps + task % qps) == 1);
                if (role & 1) assert(task / qps >= 2);
                for (unsigned r = 0; r < 32; ++r) {
                    const unsigned src = r ^ (role << 3);
                    const unsigned first = src ^ ((role & 2) ? 16 : 0);
                    assert((first ^ ((role & 1) ? 8 : 0)) == r);
                }
            }
        for (auto count : owners) assert(count == 1);
    }
    static_assert(UbxCombineProfile::final_end7 < UbxCombineProfile::kWords);

    // Sweep every tail, including low-half-only waves and idle QPs.
    for (unsigned b = 0; b <= 512; ++b) {
        std::array<unsigned, 512> seen{};
        for (unsigned q = 0; q < qps; ++q) {
            auto stripe = Partition(b, q);
            if (b >= 128U) {
                const unsigned n = stripe.end - stripe.begin;
                std::array<unsigned, 64> logical{};
                unsigned cursor = 0U;
                for (unsigned phase = 0; phase < phases; ++phase) {
                    assert(cursor == PhaseEnd(n, phase));
                    for (unsigned lane = 0; lane < packLanes; ++lane) {
                        auto range = Quantizer(b, q * packLanes + lane);
                        unsigned length = range.end - range.begin;
                        const auto wire = WireStart(n, lane, phase);
                        for (unsigned j = PhaseLimit(n, phase); j < std::min(length, PhaseLimit(n, phase + 1)); ++j) {
                            assert(wire + j - PhaseLimit(n, phase) == cursor);
                            assert(++logical[range.begin + j - stripe.begin] == 1U);
                            ++cursor;
                        }
                    }
                    if (b == 512U) assert(cursor == (phase == 0U ? 18U : phase == 1U ? 42U : 64U));
                }
                assert(cursor == n);
                for (unsigned j = 0; j < n; ++j) assert(logical[j] == 1U);
            }
            for (unsigned qp = 0; qp < qps; ++qp) {
                const unsigned n = SourceLane(b, qp).count;
                unsigned done = 0;
                for (unsigned tile = 0; tile * 4U < n; ++tile) {
                    const unsigned first = tile / 2U * 8U, count = std::min(8U, n - first);
                    const unsigned mask = ((1U << count) - 1U) & (tile & 1U ? 240U : 15U);
                    assert(first + __builtin_ctz(mask) == done);
                    done += __builtin_popcount(mask);
                }
                assert(done == n);
            }
            for (unsigned cores : {8U, 16U, 24U, 28U, 32U, 40U, 48U}) {
                std::array<unsigned, 48> workers{};
                for (unsigned core = qps; core < cores + qps; ++core) {
                    const unsigned i = PrepackWorker(core, cores);
                    assert(i < cores && ++workers[i] == 1U);
                }
                auto deps = Producers(stripe, b, cores);
                unsigned covered = 0;
                for (unsigned i = 0; i < cores; ++i) {
                    auto area = Producer(b, i, cores);
                    auto begin = std::max(stripe.begin, area.begin), end = std::min(stripe.end, area.end);
                    assert((begin < end) == (deps.begin <= i && i < deps.end));
                    if (begin < end) covered += end - begin;
                }
                assert(covered == stripe.end - stripe.begin);
            }
            const auto lane = SourceLane(b, q);
            assert(lane.count <= 64 && lane.part < lane.slices);
            if (b > 32) assert(lane.count == LaneRows(b, q));
            for (unsigned row = 0; row < lane.count; ++row) {
                const unsigned t = lane.token(row), index = lane.index(row);
                assert(t < b && (seen[t] & (1U << lane.part)) == 0);
                seen[t] |= 1U << lane.part;
                assert(index < ReduceLayout::rows);
                assert((index + 1) * (ReduceLayout::raw / lane.slices) <= b * ReduceLayout::raw);
                if (b > 32) {
                    assert(t == LaneToken(q, row));
                    if (row % 8) assert(t == lane.token(row - 1) + 1);
                }
            }
        }
        const unsigned slices = 1;
        for (unsigned t = 0; t < b; ++t) assert(seen[t] == (1U << slices) - 1U);
    }
    for (unsigned rank = 0; rank < 32; ++rank) {
        for (unsigned src = 0; src < 32; ++src) {
            auto owner = Owner(rank, src);
            auto role = Role(rank, src);
            assert((rank >> 3) == (owner >> 3));
            assert((src ^ (role * 8)) == owner);
            assert((owner ^ (8 * (role & 1))) == (src ^ (role >= 2 ? 16 : 0)));
        }
    }
    // All 6^8 combinations, including holes. Each arriving tag releases
    // exactly one fixed slot regardless of the other lengths.
    for (unsigned code = 0; code < 1679616; ++code) {
        constexpr unsigned alphabet[] = {0, 1, 12, 13, 14, 15};
        unsigned type[8], digits = code;
        for (auto& value : type) { value = alphabet[digits % 6]; digits /= 6; }
        unsigned formats = 0U, ready = 0U;
        for (unsigned i = 8; i-- > 0;) {
            if (!type[i]) continue;
            const unsigned tag = RunField(i, type[i] == 1 ? 0 : type[i]);
            assert(!(formats & tag));
            formats |= tag;
            ready |= 1U << i;
            assert(RunMask(formats) == ready && RunFormat(formats, i) == type[i]);
            assert(RowBytes(type[i], bf16Hidden) <= ReduceLayout::raw);
        }
    }
    for (unsigned bytes = 5704; bytes <= 5704 + 4096; ++bytes) {
        const unsigned n = FrameCount(bytes);
        assert(n >= 12 && (n <= 15 || n == 17));
        assert(n * 504 >= (n == 17 ? 8192 : bytes));
        assert(n * 512 <= ReduceLayout::frameStride);
    }
    // Every K slot contributes exactly once. Exercise all assignments of eight
    // slots to four halves or a masked slot, including an entirely empty row.
    for (unsigned code = 0; code < 390625; ++code) {
        unsigned masks[4]{}, v = code, expected = 0, actual = 0;
        for (unsigned k = 0; k < 8; ++k, v /= 5) {
            unsigned role = v % 5;
            if (role == 4) continue;
            masks[role] |= 1U << k;
            expected += (k + 3U) * (k + 1U);
        }
        for (unsigned host = 0; host < 2; ++host) {
            unsigned slots = masks[host * 2] | masks[host * 2 + 1];
            if (slots && !(slots & (slots - 1))) {
                unsigned k = __builtin_ctz(slots);
                actual += (k + 3U) * (k + 1U);
                continue;
            }
            unsigned subtotal = 0;
            for (unsigned role = host * 2; role < host * 2 + 2; ++role)
                for (unsigned m = masks[role]; m; m &= m - 1) {
                    unsigned k = __builtin_ctz(m);
                    subtotal += (k + 3U) * (k + 1U);
                }
            actual += subtotal;
        }
        assert(expected == actual);
    }
}
static void singleHostReturns() {
    // Every active K subset, every split across the two hosts and both
    // directions. Holes in the route cannot create a second sender.
    for (unsigned src : {0U, 15U, 16U, 31U})
        for (unsigned valid = 0; valid < 256; ++valid)
            for (unsigned high = 0; high < 256; ++high) {
                unsigned slots = 0, remote = 0;
                for (unsigned k = 0; k < 8; ++k) if (valid & (1U << k)) {
                    const unsigned peer = ((high >> k) & 1U) * 16U + (k & 1U) * 8U;
                    slots |= 1U << (8U * Role(peer, src) + k);
                    remote += (src ^ peer) >= 16U;
                }
                const auto flag = SoloHeader(src, 512, valid, high << 8U);
                assert(bool(flag) == SoloRow(slots) && bool(flag) == (remote == 1));
                assert(!SoloHeader(src, 255, valid, high << 8U));
                for (unsigned rank : {0U, 16U})
                    assert(RankSlots(0, valid | (high << 8U), rank) ==
                           RankSlots(0, valid | (high << 8U) | flag, rank));
            }
    using L = ReduceLayout;
    for (unsigned cap = soloMin; cap <= 512U; ++cap)
        assert(FoldLane(cap, 4U, 0U) + SoloBytes(32U * cap * 8U) <= 32U * cap * 8U * 2U * sizeof(int));
    std::vector<unsigned> map(SoloBytes(32U * 512U * 8U) / 4U);
    for (unsigned r = 0; r < 32U * 512U * 8U; ++r) {
        const unsigned j = r / 28U, receiver = r % 28U;
        const unsigned lane = r % 56U, task = r / 56U;
        unsigned at = receiver * 8U + (task / 128U) * 224U + (lane / 28U) * 4U + (task % 128U) / 32U;
        assert(at == receiver * 8U + (j / 256U) * 224U + (SoloIndex(j)%256U)/32U);
        assert(SoloBit(r) == (1U << (SoloIndex(j)%32U)));
        assert(SoloWord(r) == at && (at + 1) * 4U <= SoloBytes(r + 1));
        assert(!(map.at(at) & SoloBit(r)));
        map[at] |= 1U << (task & 31U);
        assert(map[at] & SoloBit(r));
    }
    for (unsigned t = 0; t < 512U; ++t) {
        const auto lane = SourceLane(512, (t >> 3U) & 7U);
        const unsigned j = t / 64U * 8U + t % 8U;
        assert(lane.ReturnSlot(j) == t && RunFormat(RunField(t, 0), j) == 1U);
        assert(L::rx + (t + 1U) * L::returnStride <= L::txDirectory);
    }
}
static void shortTeam() {
    for (unsigned a = 0; a <= 32; ++a) for (unsigned b = 0; b <= 32; ++b) {
        const bool compact = a <= 16U && b <= 16U;
        const unsigned active = compact ? ShortGatherMask(a, b) : UINT32_MAX;
        unsigned owners[32]{}, relays[32]{}, nextSender = 0;
        for (unsigned core = 0; core < 56; ++core) {
            if (compact && core >= 24 && core < 32) continue;
            if (core >= 32 || !(active & (1U << core))) {
                const unsigned sender = compact ? ShortSender(core, active) : core - 32U;
                assert(sender == nextSender++);
                continue;
            }
            assert(!compact || core < 16);
            const unsigned team = core / qps, q = core % qps;
            const auto owner = SourceLane(a, q), relay = SourceLane(b, q);
            const auto otherTeam = compact ? ShortRelayTeam(a, b, team) : RelayTeam(b, team);
            assert(!compact || owner.count > team || relay.count > otherTeam);
            for (unsigned j = 0; j < owner.count; ++j)
                if (ReturnRows(owner.count, team) & (1U << j)) ++owners[owner.token(j)];
            for (unsigned j = 0; j < relay.count; ++j)
                if (ReturnRows(relay.count, otherTeam) & (1U << j)) ++relays[relay.token(j)];
        }
        assert(nextSender == (compact ? 48U - __builtin_popcount(active) : 24U));
        for (unsigned t = 0; t < 32; ++t) {
            assert(owners[t] == unsigned(t < a));
            assert(relays[t] == unsigned(t < b));
        }
        for (unsigned rows : {0U, 1U, 8U, 17U, 32U, 256U, 2047U}) {
            unsigned done = 0;
            for (unsigned core = 0; core < nextSender; ++core) {
                const auto range = Producer(rows, core, nextSender);
                assert(range.begin == done);
                done = range.end;
            }
            assert(done == rows);
        }
    }
}

static void embeddedPairs() {
    using L = ReduceLayout;
    static_assert(L::returnStride == 16896 && L::txStride == 8704);
    // No partner from another team, wave, or partially populated tail.
    for (unsigned j = 0; j < 64; ++j) {
        for (unsigned mask = 0; mask < 256; ++mask) {
            const unsigned i = j % 8;
            assert(L::CanPair(j, mask) == ((i % 2 == 0) && (mask & (1U << (i + 1)))));
        }
    }
    constexpr unsigned width = bf16Hidden;
    constexpr unsigned words = L::returnStride / 4;
    std::vector<unsigned> rx(2U * words), tx(2U * L::txStride / 4);
    for (unsigned a : {0U, 12U, 13U, 14U, 15U}) {
        for (unsigned b : {0U, 12U, 13U, 14U, 15U}) {
            const unsigned first = a ? a * 512U : L::raw;
            const unsigned last = L::ReturnBytes(b, width), bytes = first + last;
            assert(bytes <= L::returnStride && bytes <= 2U * L::txStride);
            for (unsigned i = 0; i < 512U; i += 2U) {
                const unsigned code = ((a ? a : 1U) << 4U) | b;
                const unsigned fields = RunField(i, code >> 4U) | RunField(i + 1U, code & 15U);
                const unsigned mask = 1U << (i & 7U);
                const unsigned start = L::ReturnOffset(i + 1U, bytes);
                assert(start >= (i + 1U) * L::returnStride);
                assert(start + bytes == (i + 2U) * L::returnStride);
                assert(L::ReadOffset(i, i, fields, mask, width) == start);
                assert(L::ReadOffset(i + 1U, i + 1U, fields, mask, width) == start + first);
                // A later pair of separate writes must ignore old pair offsets.
                assert(L::ReadOffset(i, i, fields, 0, width) == L::ReturnOffset(i, L::ReturnBytes(a, width)));
            }
            for (unsigned k = 0; k < bytes / 4; ++k) tx[k] = k;
            const unsigned epoch = 10U + a * 16U + b;
            tx[bytes / 4 - 2] = epoch;
            tx[bytes / 4 - 1] = epoch ^ (((a ? a : 1U) << 4U) | b);
            const unsigned start = L::ReturnOffset(1, bytes) / 4;
            for (unsigned k = 0; k < bytes / 4; k += 128) {
                assert(rx[words - 2] == 0 && rx[2 * words - 2] != epoch);
                std::memcpy(rx.data() + start + k, tx.data() + k, 512);
            }
            assert(rx[words - 2] == 0 && rx[2 * words - 2] == epoch);
            const unsigned observed = rx.back() ^ epoch;
            assert((observed >> 4U) == (a ? a : 1U) && (observed & 15U) == b);
            assert(std::memcmp(tx.data(), rx.data() + start, bytes) == 0);
        }
    }
}

static void embeddedEpoch() {
    using L = ReduceLayout;
    static_assert((L::tx | L::rx | L::soloTx | L::returnStride) % 512U == 0);
    static_assert(L::ReturnBytes(0, 4096) == 8704 && L::ReturnBytes(12, 4096) == 6144);
    for (unsigned h = 32; h <= 4096; h += 32) {
        const auto bytes = L::ReturnBytes(0, h);
        assert(bytes % 512 == 0 && bytes >= h * 2 + 8 && bytes <= L::returnStride);
        for (unsigned slot = 0; slot < L::rows; ++slot) {
            const auto at = L::ReturnOffset(slot, bytes);
            assert(at >= slot * L::returnStride && at + bytes == L::ReturnOffset(slot, 32) + 32);
        }
    }
    // Reuse both banks across compressed/raw transitions. Copy the final
    // packet last and ensure the preceding writes cannot publish the row.
    constexpr unsigned words = L::returnStride / sizeof(uint32_t);
    std::array<uint32_t, words> bank[2]{}, tx{};
    std::mt19937 rnd(43);
    for (unsigned epoch = 1; epoch < 2049; ++epoch) {
        const unsigned packed = epoch % 5 == 0 ? 0 : 12 + epoch % 4;
        const auto bytes = L::ReturnBytes(packed, 4096);
        const auto start = L::ReturnOffset(0, bytes) / sizeof(uint32_t);
        auto& rx = bank[epoch & 1];
        const auto used = packed ? bytes - 8 : L::raw;
        for (unsigned i = 0; i < used / sizeof(uint32_t); ++i) tx[i] = rnd();
        for (unsigned i = used / sizeof(uint32_t); i < bytes / sizeof(uint32_t); ++i) tx[i] = epoch;
        tx[bytes / sizeof(uint32_t) - 1] ^= packed;
        for (unsigned i = 0; i < bytes / 512; ++i) {
            assert(rx[words - 2] != epoch);
            std::memcpy(rx.data() + start + i * 128, tx.data() + i * 128, 512);
        }
        assert(rx[words - 2] == epoch);
        const unsigned format = RunFormat(RunField(7, rx[words - 1] ^ epoch), 7);
        assert(format == (packed ? packed : 1));
        assert(std::memcmp(tx.data(), rx.data() + start, used) == 0);
    }
}

// Every physical input is read by one worker, regardless of expert skew.
static void checkScatterStrips() {
    for (unsigned workers = 24; workers <= 56; ++workers) {
        const unsigned page = workers * 256;
        for (unsigned rows : {0u, 1u, workers - 1, workers, workers + 1, workers * 64 - 1,
                              workers * 64, workers * 64 + 1, 4096u, page - 1, page, page + 1, 32768u}) {
            std::vector<unsigned> visits(rows);
            for (unsigned first = 0; first < rows; first += page) {
                const unsigned n = std::min(page, rows - first);
                const unsigned strips = n > workers * 64 ? 4 : 1;
                for (unsigned w = 0; w < workers; ++w) {
                    for (unsigned j = 0; j < strips; ++j) {
                        auto span = ScatterStrip(n, w, workers, j, strips);
                        assert(span.begin <= span.end && span.end <= n);
                        assert(span.end - span.begin <= 64);
                        for (unsigned i = span.begin; i < span.end; ++i) {
                            assert(i < (1u << 15));
                            ++visits.at(first + i);
                        }
                    }
                }
            }
            for (unsigned count : visits) assert(count == 1);
        }
    }
}

static void checkShortOutputs() {
    constexpr unsigned lanes = 28;
    for (unsigned groups = 1; groups <= 8; ++groups) {
        unsigned seen = 0;
        for (unsigned core = 0; core < lanes; ++core) {
            const unsigned r = OutputLane(core, groups, lanes);
            assert(r < lanes && !(seen & (1U << r)));
            seen |= 1U << r;
            assert((r >= lanes - groups) == (core < groups));
            for (unsigned total : {0U, 8U, 28U, 29U, 256U, 4096U, 32768U}) {
                const unsigned n = total > r ? (total - r - 1) / lanes + 1 : 0;
                assert(r + n * lanes >= total);
                if (n) assert(r + (n - 1) * lanes < total);
                if (groups == 5 && core < groups && total == 8) assert(n == 0);
                if (groups == 5 && core < groups && total == 256) assert(n == 9);
            }
        }
        assert(seen == (1U << lanes) - 1);
    }
}
int main() {
    checkShortOutputs();
    checkScatterStrips();
    shortTeam();
    embeddedEpoch();
    embeddedPairs();
    singleHostReturns();
    returnSchedule();
    static_assert(FrameAliases((1U << 21U) - 256U));
    static_assert(!FrameAliases((1U << 21U) - 255U));
    // Every possible set of K holes. Include repeated ranks, same low
    // nibble across hosts, first and last exactly representable alias.
    for (unsigned mask = 0; mask < 256; ++mask)
        for (unsigned s = 0; s < 32; ++s) {
            unsigned planes = 0, upper = 0, slots[32]{};
            for (unsigned k = 0; k < 8; ++k) {
                const unsigned rank = (s + (k % 3) + (k % 2) * 16) & 31;
                for (unsigned b = 0; b < 4; ++b)
                    planes |= ((rank >> b) & 1U) << (b * 8U + k);
                upper |= (rank >> 4) << (8U + k);
                slots[rank] |= mask & (1U << k);
                for (unsigned pos : {0U, 327679U, 327680U, 327807U, 327808U, 327935U, (1U << 21U) - 1U}) {
                    float marker = RowAlias(pos, k);
                    assert(marker == -float(pos * 8U + k + 1U));
                    assert((AliasKey(marker) >> 3U) == pos);
                    assert((AliasKey(marker) & 7U) == k);
                }
            }
            for (unsigned r = 0; r < 32; ++r)
                assert(RankSlots(planes, mask | upper, r) == slots[r]);
        }
    for (unsigned mask = 0; mask < 256; ++mask)
        for (unsigned frames = 0; frames <= 15; ++frames) {
            unsigned formats = 0;
            for (unsigned j = 0; j < 8; ++j)
                if (mask & (1U << j)) formats |= RunField(j, frames);
            assert(RunMask(formats) == mask);
        }
    dispatchFolds();
    scheduling();
    for(unsigned b: {0U,1U,7U,8U,9U,31U,32U,128U,256U,448U,512U,1024U}) {
        unsigned last=0;
        for(unsigned q=0;q<qps;++q) {
            auto s=Partition(b,q);
            assert(s.begin==last && s.end>=s.begin);
            assert(s.end-s.begin<=((b+7)/8));
            last=s.end;
        }
        assert(last==b);
    }
    for(unsigned m:{32U,128U,256U,512U,1024U}) {
        auto data=DispatchServerDedupDataLayout(m,4096,8,640,EpServerDedupInputMode::SmoothInt8);
        auto p=PlanPrepack(data,m,48);
        assert(p.rx<p.done && p.done<p.tx && p.tx<p.ready && p.ready+48*32+8*512<=p.mirror && p.mirror+2*m*data.tokenStride<=p.mirrorDone && p.mirrorDone+16*512<=p.end);
        assert(p.end<=data.relayOffset+data.relayBytes);
        assert(p.rx+m*data.tokenStride<=p.routeRx && p.routeRx+m*32U<=p.done);
        assert(p.done+7U*512U+64U<=p.tx && p.routeTx+m*32U+32U<=p.routeMirror);
        for(unsigned n=0;n<=m && n<=128U;++n) {
            const unsigned bytes=(n*32U+32U+511U)&~511U;
            auto src=p.routeMirror-bytes, dst=p.done+32U-bytes;
            assert(!(src%512U) && !(dst%512U) && src>=p.routeTx && dst>=p.routeRx);
            assert(src+bytes-32U-n*32U>=src && dst+bytes-32U-n*32U==p.done-n*32U);
        }
        assert(p.rx%512==0 && p.tx%512==0 && p.ready%32==0);
        assert(data.relayReadIndexWireOffset != data.readIndexPayloadOffset);
        for(unsigned rank=0;rank<32;++rank) assert((rank^16)/16 != rank/16);
    }
    for(unsigned expert:{0U,19U,319U,639U,1023U})
        for(unsigned ordinal:{0U,511U,1023U,1024U,16383U,65535U}) {
            auto w=RouteEntry(expert,ordinal);
            assert(RouteExpert(w)==expert && RouteOrdinal(w)==ordinal);
        }
    for(unsigned b:{1U,32U,128U,256U,448U,512U}) {
        assert(WireCapacity(32,8,b,512)==512);
        auto tiling=deepep::ubx::v2_tiling(32,b,4096,8,640,11,512,56,16,240*1024);
        UbxCombine::EpServerDedupCombineTilingData td{};
        std::memcpy(&td,tiling.data(),sizeof(td));
        assert(td.bs==b && td.numMaxTokensPerRank==512 && td.tilingKey==8);
    }
    assert(UbxCombine::CombineRemoteRelayWorkers(32,8,36)==8);
    const auto partial=UbxCombine::CombinePartialReceiverCount(32,8,UbxCombine::EpCombineRecvCoreCount(56));
    assert(partial+UbxCombine::CombineFinalReceiverCount(32,8,UbxCombine::EpCombineRecvCoreCount(56))==UbxCombine::EpCombineRecvCoreCount(56));
    assert(UbxCombine::CombineRelayProducerCount(32,8,56)==56-UbxCombine::EpCombineRecvCoreCount(56)+partial);
    std::mt19937 rng(12345);
    std::vector<uint16_t> raw(bf16Hidden);
    for(unsigned b=0;b<=512;++b) {
        const auto dir=DirectoryOwner(b,48);
        if(dir) {
            assert(dir>=8 && dir<56);
            const auto s=Producer(b,PrepackWorker(dir,48),48);
            assert(s.begin==s.end);
        }
        if(b<=32) assert(dir==15);
    }
    codecModel(raw,true);
    for(unsigned base: {0U,1U,63U,126U,127U}) {
        for(auto& x:raw) {unsigned hi=((base+37*(rng()%3))&127)|(rng()%2*128);x=uint16_t(hi*256+(rng()%256));}
        // Keep the sample intact while exercising the 12-frame edge.
        for(unsigned i=0;i<440;++i) raw[512+i]=uint16_t((((base+17)&127)|128)*256+i%256);
        codecModel(raw,true);
        raw[952]=uint16_t((((base+17)&127)|128)*256);
        codecModel(raw,false);
    }
    for(auto& x:raw) x=uint16_t(rng());
    codecModel(raw,false);
    std::cout << "EP32 RoCE host protocol checks passed\n";
}
