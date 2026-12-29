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

// Model three non-adjacent magnitude bins, the sign plane and literal stream.
static void codecModel(const std::vector<uint16_t>& raw, unsigned base, bool expectPacked) {
    constexpr unsigned n=bf16Hidden, groups=n/256, plane=groups*32, palette=n+plane*3, body=palette+8+groups*4;
    std::vector<uint8_t> packed(body+n+256, 0), decoded;
    auto setbit = [&](unsigned p,unsigned i,bool v) { if(v) packed[n+p*plane+i/8]|=uint8_t(1u<<(i%8)); };
    unsigned literals=0;
    for(unsigned i=0;i<n;++i) {
        const unsigned high=raw[i]>>8, mag=high&127;
        const unsigned code=mag==base?0:mag==((base+13)&127)?1:mag==((base+55)&127)?2:3;
        packed[i]=uint8_t(raw[i]);
        setbit(0,i,high>>7); setbit(1,i,code&1); setbit(2,i,code&2);
        if(code==3) packed[body+literals++]=uint8_t(mag);
    }
    const unsigned candidate=(body+32+literals+503)/504;
    const bool fits=candidate<ReduceLayout::memberStride/512;
    assert(fits==expectPacked);
    unsigned frames=fits ? candidate : ReduceLayout::memberStride/512;
    std::vector<uint32_t> wire(128*frames);
    auto* bytes=reinterpret_cast<uint8_t*>(wire.data())+32;
    if (fits) std::memcpy(bytes,packed.data(),body+literals);
    else std::memcpy(bytes,raw.data(),raw.size()*2);
    auto saved=wire;
    constexpr unsigned epoch=0x8000103U;
    for(unsigned f=0;f<frames;++f) {
        if(f+1<frames) {
            wire[frames*126+f*2]=wire[f*128+126];
            wire[frames*126+f*2+1]=wire[f*128+127];
        }
        wire[f*128+126]=epoch;
        wire[f*128+127]=~epoch^(f==0?frames:0U);
    }
    auto ready=[&](){
        for(unsigned f=0;f<frames;++f)
            if(wire[f*128+126]!=epoch || wire[f*128+127]!=(~epoch^(f==0?frames:0U))) return false;
        return true;
    };
    assert(ready());
    for(unsigned f=0;f<frames;++f) {
        --wire[f*128+126];
        assert(!ready());
        ++wire[f*128+126];
    }
    for(unsigned f=0;f+1<frames;++f) {
        wire[f*128+126]=wire[frames*126+f*2];
        wire[f*128+127]=wire[frames*126+f*2+1];
    }
    assert(!std::memcmp(saved.data(),wire.data(),fits ? 32+body+literals : 32+raw.size()*2));
    if (!fits) return;
    std::memcpy(packed.data(),bytes,body+literals);
    auto bit=[&](unsigned p,unsigned i){return (packed[n+p*plane+i/8]>>(i%8))&1U;};
    unsigned r=0;
    for(unsigned i=0;i<n;++i) {
        unsigned neg=bit(0,i), l=bit(1,i), h=bit(2,i);
        unsigned high=((l&&h)?packed[body+r++]:((base+(h?55:l?13:0))&127))|(neg<<7);
        assert(uint16_t(packed[i] | high<<8)==raw[i]);
    }
    assert(r==literals);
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
            for (unsigned cores : {8U, 16U, 24U, 28U}) {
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
            auto n = LaneRows(b, q);
            assert(n <= 64 && 2 + 2 * ((n + 1) / 2) <= 66);
            for (unsigned row = 0; row < n; ++row) {
                auto t = LaneToken(q, row);
                assert(t < b && !seen[t]++);
                if (row & 1) assert(t == LaneToken(q, row - 1) + 1);
                else assert(t % 2 == 0);
            }
        }
        for (unsigned t = 0; t < b; ++t) assert(seen[t] == 1);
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
    // Each contiguous run is covered exactly once; empty slots are never written.
    for (unsigned mask=0;mask<256;++mask) {
        unsigned sent=0, active=mask;
        while(active) {
            const unsigned start=__builtin_ctz(active), length=__builtin_ctz(~(active>>start));
            unsigned bits=((1U<<length)-1U)<<start;
            assert(!(sent&bits) && !(bits&~mask));
            sent|=bits;active&=~bits;
        }
        assert(sent==mask);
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
int main() {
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
        auto p=PlanPrepack(data,m,28);
        assert(p.rx<p.done && p.done<p.tx && p.tx<p.ready && p.ready+28*32+8*512<=p.mirror && p.mirror+2*m*data.tokenStride<=p.mirrorDone && p.mirrorDone+16*mirrorReadyStride<=p.end);
        assert(p.end<=data.relayOffset+data.relayBytes);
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
    for(unsigned base: {0U,1U,63U,126U,127U}) {
        const unsigned keys[3]={0,13,55};
        for(auto& x:raw) {
            unsigned hi=((base+keys[rng()%3])&127)|(rng()%2*128);
            x=uint16_t(hi*256+(rng()%256));
        }
        unsigned last=0;
        for(unsigned n: {0U,312U,313U,816U,817U,1320U,1321U,1824U,1825U,2328U,2329U}) {
            for(;last<n;++last) raw[last]=uint16_t((((base+17)&127)|(last%2*128))*256+last%256);
            codecModel(raw,base,n<=2328);
        }
    }
    for(auto& x:raw) x=uint16_t(rng());
    codecModel(raw,63,false);
    std::cout << "EP32 RoCE host protocol checks passed\n";
}
