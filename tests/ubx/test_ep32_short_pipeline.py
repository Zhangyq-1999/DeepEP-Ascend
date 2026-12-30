"""CPU checks of the device slot mapping, raw frame round trip and short readiness mask."""

from pathlib import Path
import shutil
import subprocess

import pytest


def test_short_pipeline(tmp_path):
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    dispatch = (root / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()
    combine = (root / "csrc/ubx/kernels/combine_ep32.h").read_text()

    def function(src, name):
        start = src.index("inline void " + name + "(")
        return src[start:src.index("\n}", start) + 2] + "\n"

    # Shuffle-up reads earlier lanes. Ballot results are only committed by
    # lane zero, so simulate those kernels in reverse lane order.
    source = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <deep_ep/layout/ep/token.hpp>
#include <algorithm>
#include <cassert>
#include <numeric>
#include <random>
#include <set>
using namespace deep_ep;
using namespace deep_ep::ep32_roce;
using L = ReduceLayout;
#define __ubuf__
struct { unsigned x; } threadIdx;
uint32_t seq, votes[10], shfl[6][32];
uint32_t asc_shfl_up(uint32_t v, uint32_t d, uint32_t) {
    auto *p = shfl[seq++];
    unsigned i = threadIdx.x;
    p[i] = v;
    return p[i >= d ? i - d : i];
}
uint32_t asc_ballot(bool b) {
    auto& word = votes[seq++];
    if (threadIdx.x == 31) word = 0;
    if (b) word |= 1U << threadIdx.x;
    return word;
}
namespace WaveCodec {
struct Row { static inline uint32_t payload = 8192; };
constexpr uint32_t rawFrames = 17;
}
"""
    source += function(dispatch, "ScanFourExperts")
    source += "template<uint32_t Groups, uint32_t Capacity, uint32_t Stride>\n"
    source += function(dispatch, "MapRelativeRows")
    source += function(combine, "StampFrames") + function(combine, "UnstampFrames")
    source += function(combine, "RestorePair")
    source += "constexpr uint32_t probeWords = WaveCodec::rawFrames * 8U;\n"
    source += function(combine, "ShortMask")
    source += r"""
int main() {
    constexpr uint32_t generation = 0x32cc1122;
    std::mt19937 rng(4321);
    for (uint32_t rank = 0; rank < 32; ++rank) {
        std::set<uint64_t> addresses;
        for (unsigned e = 0; e < 20; ++e) for (unsigned src = 0; src < 32; ++src) {
            auto a = CountFrame(640, 32, 28, rank, src, e, true);
            auto b = CountFrame(640, 32, 28, rank, src & 16U, e, true);
            assert(a.recordOffset == b.recordOffset + (src % 16)*20*512);
            assert(addresses.insert(a.recordOffset).second);
        }
        for (unsigned scenario = 0; scenario < 8; ++scenario) {
            uint32_t counts[640]{}, relative[640], ends[6]{};
            for (unsigned i = 0; i < 640; ++i) {
                if (scenario < 5) counts[i] = (i == 128*scenario+127 ? 512 : 0);
                if (scenario == 6) counts[i] = (i%20 == 0 ? 0 : rng()%15);
                if (scenario == 7) counts[i] = i >= 384 ? 512 : 0;
                relative[i] = counts[i];
            }
            for (unsigned g=0; g<5; ++g) {
                int64_t totals[4]{};
                uint32_t ticket[8]{};
                for (threadIdx.x=0; threadIdx.x<32; ++threadIdx.x) {
                    seq=0;
                    ScanFourExperts(relative+128*g, totals, ticket, generation);
                }
                assert(ticket[0]==generation && ticket[1]==~generation);
                unsigned n=0;
                for (unsigned j=0; j<128; ++j) {
                    n+=counts[g*128+j];
                    assert(relative[g*128+j]==n);
                }
                assert(ticket[2]==n);
                ends[g+1]=ends[g]+n;
                for (int e=0; e<4; ++e) {
                    auto* x = counts+128*g+32*e;
                    assert(totals[e]==std::accumulate(x,x+32,0));
                }
            }
            uint32_t prefix[640];
            std::partial_sum(counts,counts+640,prefix);
            for (unsigned r=0; r<28; ++r) {
                if (ends[5]<=r) continue;
                unsigned n=(ends[5]-1-r)/28+1, last=r+(n-1)*28;
                int32_t slice[640];
                std::fill(slice,slice+640,-1);
                for (unsigned g=0; g<5; ++g)
                    if (ends[g+1]>r && ends[g]<=last)
                        std::copy_n(relative+g*128,128,slice+g*128);
                uint32_t slots[4682]{}, todo[4682]{};
                for (threadIdx.x=0; threadIdx.x<256; ++threadIdx.x)
                    MapRelativeRows<5,512,28>(slice,ends,slots,todo,rank,r,n);
                for (unsigned i=0; i<n; ++i) {
                    unsigned row=r+i*28, e=std::upper_bound(prefix,prefix+640,row)-prefix;
                    assert(slots[i]==(((rank+e)&31U)*20+e/32)*512 + row-(e?prefix[e-1]:0));
                    assert(todo[i]==i);
                }
            }
        }
    }

    static_assert(L::HalfFrame(0,0)==L::HalfFrame(1,0));
    static_assert(L::HalfFrame(3,31)+L::frameStride==L::end);
    static_assert(L::HalfFrame(1,31)+L::frameStride==L::HalfFrame(2,0));
    for (uint32_t n : {12U,13U,14U,15U,17U}) {
        uint32_t data[2176], ref[2176];
        for (auto &x:ref) x=rng();
        std::copy_n(ref,2176,data);
        for (threadIdx.x=0;threadIdx.x<32; ++threadIdx.x)
            StampFrames(data,n,generation);
        for (uint32_t f=0; f<n; ++f) {
            assert(data[128*f+126]==generation);
            assert(data[128*f+127]==(~generation^n));
        }
        for (threadIdx.x=0;threadIdx.x<32; ++threadIdx.x)
            UnstampFrames(data,data+128*(n-1),n);
        assert(std::equal(ref,ref+std::min(n*126,2048U),data));
    }
    // Simulate the exact two DMA ranges in FetchRaw. An unframed
    // neighbor may be self-owned or released by an ordered notification.
    for (unsigned n=5;n<=17;++n) for (unsigned active=1;active<=3;++active) {
        WaveCodec::Row::payload=std::min(8192U,n*504U);
        uint32_t input[4096], saved[4096], tails[80]{};
        for (auto &x:saved) x=rng();
        std::copy_n(saved,4096,input);
        for (int slot=0;slot<2;++slot) if (active & (1U<<slot)) {
            uint32_t data[2176]{};
            auto* row=input+slot*2048;
            std::copy_n(row,2048,data);
            for (threadIdx.x=0;threadIdx.x<32;++threadIdx.x)
                StampFrames(data,n,generation);
            std::copy_n(data,std::min(2048U,n*128),row);
            if (n==17) std::copy_n(data+2048+88,40,tails+40*slot);
        }
        for (threadIdx.x=0;threadIdx.x<64;++threadIdx.x)
            RestorePair(input,tails,active,n);
        for (int slot=0;slot<2;++slot) {
            auto* row=input+2048*slot;
            auto count=active&(1U<<slot) ? std::min(2048U,n*126) : 2048U;
            assert(std::equal(row,row+count,saved+2048*slot));
        }
    }
    WaveCodec::Row::payload=8192;
    for (unsigned pass=0;pass<1024;++pass) {
        uint32_t probes[9*probeWords+80]{}, formats[8]{};
        unsigned mask=pass&511U, local=rng()&255U, ready=0U;
        for (unsigned k=0;k<9;++k) {
            const unsigned bit=1U<<k;
            if (!(mask&bit)) continue;
            bool commit=k!=8 && (rng()&1U);
            if (commit) {
                auto* p=probes+9*probeWords+8*k;
                p[0]=generation;p[1]=~generation;p[2]=99+k;
            }
            const unsigned missed=(pass+k)%21;
            for (unsigned f=0; f<17; ++f) {
                auto* p=probes+k*probeWords+8*f;
                p[6]=generation-(missed==f);
                p[7]=~generation^17U;
            }
            if (commit || (missed>=17 && !(bit&local))) ready|=bit;
        }
        for (threadIdx.x=32;threadIdx.x--;) {
            seq=0;
            ShortMask(probes,formats,mask,local,generation);
        }
        assert(probes[9*probeWords+64U]==ready);
        for (unsigned k=0;k<8;++k) if (ready&(1U<<k)) {
            bool commit = probes[9*probeWords+k*8]==generation;
            assert(formats[k]==((local&(1U<<k)) ? 99+k : (commit?0U:17U)));
        }
    }
}
"""
    path = tmp_path / "short.cpp"
    path.write_text(source)
    exe = tmp_path / "short"
    subprocess.run([cxx, "-std=c++17", "-O2", "-I", str(root / "deep_ep/include"),
                    str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
