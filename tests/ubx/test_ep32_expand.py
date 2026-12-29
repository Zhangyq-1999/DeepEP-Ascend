"""Exercise the actual EP32 expansion loop with synchronous host DMA substitutes."""

from pathlib import Path
import shutil
import subprocess

import pytest


@pytest.mark.parametrize("stages", [False, True])
def test_expansion(tmp_path, stages):
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    src = (root / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()
    start = src.index("template <class Layout>\n__aicore__ inline void expand_paired_counts")
    function = src[start:src.index("template <class Layout, class XType>", start)]
    # Two nodes, two eight-rank groups per node. The host model stores the
    # selected source image only. Expert destinations are checked on delivery.
    test = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>
using namespace deep_ep;
#define __ubuf__
#define asc_sync_notify(...) ((void)0)
#define asc_sync_wait(...) ((void)0)
#define asc_copy_gm2ub_align(d,s,n,len,...) std::memcpy((d),(s),(len))
namespace math {using std::min;}
namespace PacketReceiveLayout {constexpr unsigned kMarkerOffset=480; constexpr float kCompact=1;}
constexpr auto compactData() {
    auto data=DispatchServerDedupDataLayout(512,4096,8,640,EpServerDedupInputMode::SmoothInt8);
    data.relayOffset=0;
    data.dispatchOffset=1ULL<<30;
    return data;
}
struct Sim {
    using layout_t=Sim;
    static constexpr bool kPairCount=true;
    static constexpr unsigned kPairCountBytes=1280;
    struct CountLayout {unsigned cntOffset;};
    static constexpr CountLayout kCountLayout{0};
    static constexpr unsigned kEp32Qps=8, kNumMaxTokensPerRank=512, kNumLocalExperts=20;
    static constexpr unsigned kSenderLanes=5, kNumVecCores=56;
    static constexpr auto kData=compactData();
    static constexpr auto kPrepack=ep32_roce::PlanPrepack(kData,512,48);
    struct {struct {alignas(64) uint8_t wire[5*kData.tokenStride];} sender;} buffers;
};
constexpr auto d=Sim::kData;
constexpr auto plan=Sim::kPrepack;
constexpr uint64_t pitch=d.tokenStride;
uint8_t* local;
alignas(32) uint8_t counts[16][32*20*512];
struct View {
    unsigned rank, num_ranks=32;
    uint8_t* local_ptr(){return local;}
    uint8_t* peer_ptr(unsigned r){assert((rank>>4)==(r>>4));return counts[r&15];}
};
enum {PIPE_MTE2, PIPE_MTE3, PIPE_S};
template<int,int> void Sync() {}
namespace count_ub {
void Store(uint8_t* dst,uint8_t* src,unsigned size,unsigned,unsigned,bool){std::memcpy(dst,src,size);}
}
struct Profile {
    unsigned Clock(){return 1;}
    void Detail(unsigned, unsigned){}
    template<int> void Mark(){}
};
struct DispatchContext {
    View view; struct {unsigned index;} core;
    Profile* profile;
    unsigned magic=2, num_tokens=0;
    uint64_t window_offset=0;
};
unsigned seen[4][512][8], posted[2][512], actual[4]={512,1,449,33};
unsigned expertOf(unsigned source, unsigned token, unsigned slot) {
    return (source*47+token*13+slot*71)%640;
}
bool enabled(unsigned token, unsigned k){return token%11!=0 && (token+k)%3!=0;}
namespace comm {
void Packet(View v,unsigned peer,uint64_t off,uint8_t* row,unsigned bytes,unsigned,bool){
    if(off>=plan.mirror && off<plan.end) {
        assert(peer==(v.rank^8));
        if(off>=plan.mirrorDone) {
            assert(bytes==32 && off+bytes<=plan.end);
        } else {
            assert(bytes==pitch);
            auto word=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
            assert(!posted[word[0]>>4][word[1]]++);
        }
        return;
    }
    assert(bytes==pitch && (v.rank>>3)==(peer>>3));
    auto h=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
    auto idx=reinterpret_cast<unsigned*>(row+d.relayReadIndexWireOffset);
    unsigned src=h[0],t=h[1],k=h[2],e=expertOf(src,t,k);
    assert(k<8 && t<actual[src>>3] && enabled(t,k));
    assert(!seen[src>>3][t][k]++ && h[3]==1 && h[4]==peer);
    assert(peer==e/20 && idx[0]==0 && idx[1]==1000+k);
    assert(off==DispatchServerDedupDispatchOffset(d,src,peer,e%20,t,32,20,512));
}
}
""" + function + r"""
int main() {
    std::vector<uint8_t> arena(plan.end-plan.rx+16*Sim::kPairCountBytes);
    // Shift all data addresses by a fixed window offset in the mock instead
    // of allocating an entire per-rank device window.
    static Sim sim{};
    Profile profile;
    for(unsigned rank: {0U,7U,8U,14U,16U,23U,24U,30U}) {
        std::memset(seen,0,sizeof(seen));
        std::memset(posted,0,sizeof(posted));
        std::fill(arena.begin(),arena.end(),0);
        local=arena.data();
        std::memset(counts,0,sizeof(counts));
        for(unsigned i=0;i<320;++i){
            auto* record=reinterpret_cast<unsigned*>(local+plan.end+8*Sim::kPairCountBytes+i*32);
            record[0]=0x3f800000; record[1]=i;
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8), count=actual[src>>3];
            auto image=role&1 ? plan.mirror+(role/2)*512*pitch : role ? plan.rx : plan.tx;
            for(unsigned t=0;t<count;++t) {
                auto row=local+image+t*pitch;
                auto h=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
                auto idx=reinterpret_cast<unsigned*>(row+d.relayReadIndexWireOffset);
                h[0]=src; h[1]=t; h[3]=1; h[4]=h[5]=h[6]=0;
                for(unsigned k=0;k<8;++k) if(enabled(t,k)) {
                    unsigned e=expertOf(src,t,k);
                    h[4]|=1U<<(e/160); h[6]|=1U<<k;
                    idx[2*h[5]]=ep32_roce::RouteEntry(e,t);
                    idx[2*h[5]+1]=1000+k;
                    h[5]++;
                }
            }
            if(!role) continue;
            for(unsigned q=0;q<8;++q) {
                uint64_t pos=role&1 ? plan.mirrorDone+((role/2)*8+q)*512 : plan.done+q*512;
                auto m=reinterpret_cast<unsigned*>(local+pos);
                m[0]=2;m[1]=count;m[2]=~2U;m[3]=m[4]=0;
                auto stripe=ep32_roce::Partition(count,q);
                for(unsigned t=stripe.begin;t<stripe.end;++t) {
                    auto h=reinterpret_cast<unsigned*>(local+image+t*pitch+d.headerWireOffset);
                    auto bit=t-stripe.begin;
                    if(h[4]&(1U<<(rank/8))) m[3+bit/32]|=1U<<(bit%32);
                }
            }
        }
        // Supply the other card's mirror image independently in the receive
        // phase. A send to another rank must not overwrite this rank's RX.
        for(unsigned c=0;c<28;++c) {
            DispatchContext ctx{{rank},{c},&profile,2,actual[rank>>3]};
            expand_ep32_stripes(ctx,&sim);
        }
        for(unsigned i=0;i<16;++i){
            auto* frame=reinterpret_cast<unsigned*>(counts[i]+(rank^16)*20*512);
            for(unsigned j=0;j<20;++j) assert(frame[8*j+1]==20*i+j);
            assert(frame[8*20]==0x3f800000);
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8);
            for(unsigned t=0;t<actual[src>>3];++t) {
                bool mirror=false;
                for(unsigned k=0;k<8;++k) {
                    unsigned group=expertOf(src,t,k)/160;
                    assert(seen[src>>3][t][k]==unsigned(enabled(t,k) && group==rank/8));
                    mirror|=enabled(t,k) && group==(rank/8^1);
                }
                if(!(role&1)) assert(posted[src>>4][t]==unsigned(mirror));
            }
        }
    }
}
"""
    source = tmp_path / "expand.cpp"
    source.write_text(test)
    exe = tmp_path / "expand"
    subprocess.run([compiler, "-std=c++17", "-O2", *(["-DDEEPEP_EP32_STAGES"] if stages else []),
                    "-I", str(root / "deep_ep/include"), str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True, timeout=10)
