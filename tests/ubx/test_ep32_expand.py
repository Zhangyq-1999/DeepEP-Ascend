"""Exercise the actual EP32 expansion loop with synchronous host DMA substitutes."""

from pathlib import Path
import shutil
import subprocess

import pytest


@pytest.mark.parametrize("stages", [False, True])
@pytest.mark.parametrize("record_counts,shared", [(False, False), (True, False), (True, True)])
@pytest.mark.parametrize("lanes", [5, 8])
def test_expansion(tmp_path, stages, record_counts, lanes, shared):
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    src = (root / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()
    start = src.index("template <class Layout>\n__aicore__ inline void expand_paired_counts")
    mapper = src[src.index("template <uint32_t Experts, uint32_t Capacity, uint32_t Stride>"):
                 src.index("// Stable physical slot positions")]
    function = mapper + src[start:src.index("template <class Layout, class XType>", start)]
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
#define __gm__
#define __simt_vf__
#define __simt_callee__
#define __launch_bounds__(n)
#define __popc __builtin_popcount
#define dim3 unsigned
// Replay the actual fold encoder until the four warp collectives
// (ballot, then three xor shuffles) have propagated across all lanes.
struct {unsigned x;} threadIdx;
uint32_t votes[8][8], laneValue[6][256];
unsigned vote, shuffle;
unsigned asc_ballot(bool b) {
    auto& bits = votes[vote++][threadIdx.x / 32];
    if(b) bits |= 1U << (threadIdx.x & 31);
    return bits;
}
unsigned asc_shfl(unsigned value, unsigned lane, unsigned) {
    auto* warp=laneValue[shuffle++]+(threadIdx.x & ~31U);
    warp[threadIdx.x & 31U]=value;
    return warp[lane];
}
template<auto Kernel, class... Args>
void asc_vf_call(unsigned workers, Args... args) {
    std::memset(votes,0,sizeof(votes));
    std::memset(laneValue,0,sizeof(laneValue));
    for(unsigned pass=0;pass<4;++pass) for(threadIdx.x=0;threadIdx.x<workers;++threadIdx.x) {
        vote=shuffle=0;
        Kernel(args...);
    }
}
enum {EVENT_ID0, EVENT_ID1, EVENT_ID2, EVENT_ID3, EVENT_ID4};
bool pendingEvent[4][4][5];
unsigned outstanding, packedStripes, overlap;
void asc_sync_notify(unsigned src,unsigned dst,unsigned id) {
    assert(!pendingEvent[src][dst][id]);
    if(id==EVENT_ID4 && (pendingEvent[src][dst][0] || pendingEvent[src][dst][1])) ++overlap;
    pendingEvent[src][dst][id]=true; ++outstanding;
}
void asc_sync_wait(unsigned src,unsigned dst,unsigned id) {
    assert(pendingEvent[src][dst][id]);
    pendingEvent[src][dst][id]=false; --outstanding;
}
#define asc_copy_gm2ub_align(d,s,n,len,a,b,c,mode,src,dst) do { \
    for(unsigned rep=0; rep<(n); ++rep) std::memcpy((d)+rep*(dst),(s)+rep*(src),(len)); \
    if (holdTail && (n)==2 && (len)==32 && (src)>=pitch && (dst)==32) { \
        reinterpret_cast<unsigned*>(d)[10]=0; ++earlyProbes; \
    } else if (holdTail && (n)==1 && (len)==32 && (src)==32 && (dst)==32 && \
               uintptr_t(s)>=uintptr_t(local)+plan.rx && uintptr_t(s)<uintptr_t(local)+plan.rx+512*pitch && \
               (uintptr_t(s)-uintptr_t(local)-plan.rx+32)%pitch==0) { \
        if (awaiting==0) { \
            awaiting=uintptr_t(s); reinterpret_cast<unsigned*>(d)[4]=0; ++staleProbes; \
        } else { assert(awaiting==uintptr_t(s)); awaiting=0; } \
    } else if (holdTail && (len)>=pitch && uintptr_t(s)>=uintptr_t(local)+plan.rx && uintptr_t(s)<uintptr_t(local)+plan.rx+512*pitch) { \
        assert(!awaiting); \
    } \
} while(0)
#define asc_copy_ub2gm_align(d,s,n,len,mode,dst,src) do { \
    if ((dst)==::pitch && (src)==(len) && (len)<::pitch) ++packedStripes; \
    for(unsigned rep=0; rep<(n); ++rep) std::memcpy((d)+rep*(dst),(s)+rep*(src),(len)); \
} while(0)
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
    static constexpr bool kSharedFrames=SHARED;
    static constexpr unsigned kFrames=1U<<30;
    static constexpr bool SharedFrames(unsigned n) {return SHARED && n>=16 && n<=128;}
    static constexpr bool kPairCount=true, kRecordCounts=RECORD_COUNTS, kStreamPaired=false;
    static constexpr unsigned kNumTopk=8,kPrepackWorkers=48;
    static constexpr bool DirectStripe(unsigned n) {return n<=128;}
    struct {uint32_t routes[512*8]; alignas(32) uint8_t phases[16384];} workspace;
    static constexpr unsigned kPairCountBytes=1280;
    struct CountLayout {unsigned cntOffset;};
    static constexpr CountLayout kCountLayout{0};
    static constexpr unsigned kEp32Qps=8, kNumMaxTokensPerRank=512, kNumLocalExperts=20;
    static constexpr unsigned kSenderLanes=LANES, kNumVecCores=56;
    static constexpr auto kData=compactData();
    static constexpr auto kPrepack=ep32_roce::PlanPrepack(kData,512,48);
    struct {struct {alignas(64) uint8_t wire[kSenderLanes*kData.tokenStride];} sender;} buffers;
};
constexpr auto d=Sim::kData;
constexpr auto plan=Sim::kPrepack;
constexpr uint64_t pitch=d.tokenStride;
bool holdTail;
unsigned earlyProbes=0, staleProbes=0;
uintptr_t awaiting=0;
uint8_t* local;
alignas(32) uint8_t counts[16][plan.end];
struct View {
    unsigned rank, num_ranks=32;
    uint8_t* local_ptr(){return local;}
    uint8_t* peer_ptr(unsigned r){assert((rank>>4)==(r>>4));return counts[r&15];}
};
enum {PIPE_MTE2, PIPE_MTE3, PIPE_S, PIPE_V};
enum class asc_load_l2_cache_mode { NORMAL_FIRST_VICTIM, NOTALLOC_CLEAN };
template<int,int> void Sync() {}
void asc_sync_pipe(int pipe){assert(pipe==PIPE_MTE3);}
namespace count_ub {
void Store(uint8_t* dst,uint8_t* src,unsigned size,unsigned,unsigned,bool){std::memcpy(dst,src,size);}
}
struct Profile {
    unsigned Clock(){return 1;}
    void Detail(unsigned k, uint64_t v) {
        if(k==62) {remote=v&65535; ahead=v>>48; markers=(v>>32)&65535;}
    }
    unsigned ahead=0, markers=0;
    template<int> void Mark(){}
    unsigned prefix=0, remote=0;
    template<int W> void Value(unsigned v){if(W==14)prefix=v;}
};
struct DispatchContext {
    View view; struct {unsigned index;} core;
    Profile* profile;
    unsigned magic=2, num_tokens=0;
    uint64_t window_offset=0;
    uint8_t* relay_read_index=nullptr;
};
struct CountPhaseState {};

void Load(void* dst,void* src,unsigned n){std::memcpy(dst,src,n);}
// Model the vector histogram on the host. Check both the VF and the
// capacity-checked path against the original route sequence below.
void trap(){assert(false);}
template<unsigned Bins,unsigned Capacity=512>
void PairedCountRecords(const unsigned* ids, unsigned entries, unsigned first, unsigned* out) {
    std::fill_n(out,8*Bins,0U);
    for(unsigned i=0;i<Bins;++i) out[8*i]=0x3f800000;
    for(unsigned i=0;i<entries;++i) {
        unsigned bin=ids[i]-first;
        if(bin<Bins) ++out[8*bin+1];
    }
    if (entries>Capacity) {
        unsigned largest=0;
        for(unsigned i=0;i<Bins;++i) largest=std::max(largest,out[8*i+1]);
        out[8*Bins+16]=largest;
    }
}
template<bool Wire>
void frame_counts(DispatchContext&,Sim* sim,unsigned* out,unsigned source,unsigned first,unsigned n,unsigned entries){
    assert(!Wire && n==40);
    PairedCountRecords<40>(sim->workspace.routes,entries,first,out);
    for(unsigned j=0;j<n;++j) out[j*8+1]|=ep32_roce::frameTag;
}
void count_slots(DispatchContext& ctx, Sim* sim, CountPhaseState&, uint32_t* out, unsigned start,
                 unsigned n, bool, bool) {
    assert(ctx.num_tokens<=128 && n==40);
    PairedCountRecords<40>(sim->workspace.routes,8*ctx.num_tokens,start,out);
}
unsigned marks, seen[4][512][8], posted[2][512], actual[4], packets[2][512];
unsigned expertOf(unsigned source, unsigned token, unsigned slot) {
    return (source*47+token*13+(slot/2)*71+slot%2)%640;
}
bool enabled(unsigned token, unsigned k){return token==0 || (token%11!=0 && (token+k)%3!=0);}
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
    if (bytes==4) {
        assert(v.rank==peer && uintptr_t(row)%32==0);
        float mark;
        std::memcpy(&mark,row,4);
        const unsigned ref=unsigned(-mark)-1, k=ref&7;
        const unsigned pos=(ref>>3)-d.dispatchBytes/pitch;
        assert(pos<256);
        const unsigned src=pos>=128 ? peer : peer^16U, t=pos&127;
        assert(t<actual[src>>3] && enabled(t,k) && expertOf(src,t,k)/20==peer);
        assert(off==DispatchServerDedupDispatchOffset(d,src,peer,expertOf(src,t,k)%20,t,32,20,512)+480U);
        assert(!seen[src>>3][t][k]++);
        marks+=!(packets[src>>4][t]&(1U<<peer));
        packets[src>>4][t]|=1U<<peer;
        return;
    }
    assert(bytes==pitch && (v.rank>>4)==(peer>>4));
    auto h=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
    auto idx=reinterpret_cast<unsigned*>(row+d.relayReadIndexWireOffset);
    unsigned src=h[0],t=h[1],k=h[2],e=expertOf(src,t,k);
    if(Sim::DirectStripe(actual[src>>3])) {
        const unsigned bit=1U<<peer;
        assert(!(packets[src>>4][t]&bit));
        packets[src>>4][t]|=bit;
        bool first=true;
        for(unsigned j=0;j<8;++j) if(enabled(t,j) && expertOf(src,t,j)/20==peer) {
            assert(!seen[src>>3][t][j]++);
            if(Sim::SharedFrames(actual[src>>3])) {
                assert(v.rank!=peer && off==Sim::kFrames+ep32_roce::FrameRow(src,t)*pitch);
            } else if(first) assert(off==DispatchServerDedupDispatchOffset(d,src,peer,expertOf(src,t,j)%20,t,32,20,512));
            first=false;
        }
        assert(!first);
        return;
    }
    assert(k<8 && t<actual[src>>3] && enabled(t,k));
    assert(!seen[src>>3][t][k]++ && h[3]==1 && h[4]==peer);
    assert(peer==e/20 && idx[0]==0 && idx[1]==1000+k);
    assert(off==DispatchServerDedupDispatchOffset(d,src,peer,e%20,t,32,20,512));
}
}
void post_local_packet(DispatchContext& ctx, unsigned peer, uint64_t off, uint8_t* row, unsigned bytes) {
    assert((ctx.view.rank >> 4) == (peer >> 4));
    comm::Packet(ctx.view, peer, ctx.window_offset + off, row, bytes, 7U, false);
}
// Exercise short RDMA probes while leaving large transfers on the host DMA stub.
#define DEEPEP_EP32_UDMA
namespace deep_ep::ep32_roce {
template<class Layout,class Context> struct Fanout {
    static constexpr bool supported=false;
    Context& ctx;
    Layout* ub;
    unsigned fm=0,clos=0,self=0,mirrors=0;
    void Drain(){}
};
}
""" + function + r"""
int main() {
    // Exercise the device mapper with empty runs and more rows per
    // receiver than threads in one SIMT launch.
    for (unsigned rank: {0U,13U,31U}) {
        int32_t prefix[640];
        std::vector<unsigned> expected;
        for(unsigned e=0;e<640;++e) {
            unsigned size=e%7<3 ? 0U : (e*13+7)%63;
            for(unsigned j=0;j<size;++j)
                expected.push_back(((e/32)+((e%32+rank)%32)*20)*512+j);
            prefix[e]=expected.size();
        }
        for(unsigned r=0;r<28;++r) {
            unsigned n=(expected.size()+27-r)/28;
            std::vector<unsigned> slots(n,~0U),pending(n,~0U);
            asc_vf_call<MapReceiveRows<640,512,28>>(256U,prefix,slots.data(),pending.data(),rank,r,n);
            for(unsigned j=0;j<n;++j)
                assert(slots[j]==expected[r+j*28] && pending[j]==j);
        }
    }
    std::vector<uint8_t> arena(plan.end-plan.rx+16*Sim::kPairCountBytes);
    // Shift all data addresses by a fixed window offset in the mock instead
    // of allocating an entire per-rank device window.
    static Sim sim{};
    Profile profile;
    // Actual long stripes are packed by phase, not by token. Assign a
    // distinct weight bit-pattern to every slot to catch any permutation.
    local=arena.data();
    for(unsigned count: {129U, 257U, 511U, 512U}) {
        std::vector<unsigned> folds(ep32_roce::FoldLane(512,4,0)/4,0xccccccccU);
        DispatchContext ctx{{16},{0},&profile,2,count};
        ctx.relay_read_index=reinterpret_cast<uint8_t*>(folds.data());
        for(unsigned qp=0;qp<8;++qp) {
            using namespace ep32_roce;
            auto stripe=Partition(count,qp);
            auto span=stripe.end-stripe.begin;
            for(unsigned w=0;w<packLanes;++w) {
                auto range=Quantizer(count,qp*packLanes+w);
                for(unsigned phase=0;phase<phases;++phase) {
                    unsigned pos=stripe.begin+WireStart(span,w,phase);
                    for(unsigned t=range.begin+PhaseLimit(span,phase);
                        t<std::min(range.end,range.begin+PhaseLimit(span,phase+1));++t) {
                        auto row=local+plan.rx+(pos++)*pitch;
                        auto header=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
                        auto index=reinterpret_cast<unsigned*>(row+d.relayReadIndexWireOffset);
                        header[1]=t;header[6]=0xffff;
                        for(unsigned k=0;k<8;++k) {
                            index[2*k]=RouteEntry(20*(16+k),t);
                            index[2*k+1]=0x3f000000+8*t+k;
                        }
                    }
                }
            }
            save_ep32_folds<Sim>(ctx,&sim,plan.rx,2U,qp,count,stripe,~0ULL);
        }
        assert(folds[16]==count+1);
        for(unsigned t=0;t<count;++t) {
            auto* row=folds.data()+ep32_roce::FoldRow(512,2,count,t)/4;
            for(unsigned k=0;k<8;++k) assert(row[k]==0x3f000000+8*t+k);
            assert(row[8]==0x00ff0000);
        }
    }
    const unsigned batches[][4]={{1,1,1,1},{8,9,32,31},{9,17,25,32},{32,33,512,1},{32,17,0,31},{31,0,32,9},{24,18,15,6},{0,32,1,33},{32,32,32,32},{16,16,16,16},{15,16,17,18},{64,64,64,64},{65,65,65,65},{128,128,128,128},{40,41,80,128},{0,0,1,0},{7,13,23,31},{512,1,449,33},{32,128,64,129},{3,2,8,16},{55,56,57,58},{63,64,65,64},{95,96,97,98},{120,127,128,129}};
    for(const auto& batch:batches) for(unsigned rank: {0U,7U,8U,14U,16U,23U,24U,30U}) {
        std::copy(batch,batch+4,actual);
        std::memset(packets,0,sizeof(packets));
        std::memset(seen,0,sizeof(seen));
        std::vector<unsigned> folds(ep32_roce::FoldLane(512,4,0)/4,0xccccccccU);
        std::memset(posted,0,sizeof(posted));
        std::fill(arena.begin(),arena.end(),0);
        local=arena.data();
        for(auto& buffer:counts) std::memset(buffer,0,32*20*512);
        for(unsigned w=0;w<48;++w) {
            auto* ticket=reinterpret_cast<unsigned*>(local+plan.ready+32*w);
            ticket[0]=2;ticket[1]=~2U;
        }
        const auto remote=actual[(rank^16U)>>3];
        if(Sim::DirectStripe(remote)){
            auto* ids=reinterpret_cast<unsigned*>(local+plan.done-remote*32U);
            for(unsigned j=0;j<remote*8;++j) ids[j]=j+1;
        }
        for(unsigned i=0;i<320;++i){
            auto* record=reinterpret_cast<unsigned*>(local+plan.end+8*Sim::kPairCountBytes+i*32);
            record[0]=0x3f800000; record[1]=i;
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8), count=actual[src>>3];
            auto image=role&1 ? plan.mirror+(role/2)*512*pitch : role ? plan.rx : plan.tx;
            for(unsigned t=0;t<count;++t) {
                auto row=local+image+t*pitch;
                if(role==2 && Sim::DirectStripe(count)) {
                    auto* tail=reinterpret_cast<unsigned*>(row+pitch-32);
                    tail[2]=ep32_roce::GenerationWord(2);
                    tail[4]=ep32_roce::GenerationWord(0);
                }
                auto h=reinterpret_cast<unsigned*>(row+d.headerWireOffset);
                auto idx=reinterpret_cast<unsigned*>(row+d.relayReadIndexWireOffset);
                h[0]=src; h[1]=t; h[2]=0; h[3]=1; h[4]=h[5]=h[6]=0;
                for(unsigned k=0;k<8;++k) if(enabled(t,k)) {
                    unsigned e=expertOf(src,t,k);
                    if (Sim::SharedFrames(count)) h[2]|=1U<<(e/20);
                    h[4]|=1U<<(e/160); h[6]|=1U<<k;
                    if(Sim::DirectStripe(count)) h[6]|=(e/320U)<<(8U+k);
                    idx[2*h[5]]=ep32_roce::RouteEntry(e,t);
                    idx[2*h[5]+1]=1000+k;
                    h[5]++;
                }
            }
            if(!role) continue;
            for(unsigned q=0;q<8;++q) {
                uint64_t pos=role&1 ? plan.mirrorDone+((role/2)*8+q)*512 : plan.done+q*512;
                auto m=reinterpret_cast<unsigned*>(local+pos);
                if(role==2 && Sim::DirectStripe(count)) {
                    if(q<count) {m[8]=2;m[9]=count;m[10]=~2U;}
                    if(q) continue; // route metadata arrives only on QP zero
                }
                m[0]=2;m[1]=count;m[2]=~2U;m[3]=m[4]=0;
                if ((role & 1) && count <= 32 && q < count) {
                    // Produce the incoming partner frame from its own stripe
                    // with the actual device function, then clear the old
                    // header image so a legacy re-read is detected.
                    auto s=ep32_roce::Producer(count,q,8);
                    const auto n=s.end-s.begin;
                    std::memcpy(sim.buffers.sender.wire,local+image+s.begin*pitch,n*pitch);
                    std::memset(sim.workspace.phases,0xa5,sizeof(sim.workspace.phases));
                    std::vector<unsigned> tmp(folds.size());
                    DispatchContext peer{{rank^8U},{q},&profile,2,count};
                    peer.relay_read_index=reinterpret_cast<uint8_t*>(tmp.data());
                    mirror_short_fold<Sim,false>(peer,&sim,role^1U,q,count,s,pos);
                    auto bytes=n==1 ? 128U : 512U;
                    std::memcpy(m,counts[rank&15]+pos,bytes);
                    assert(!(pos%512) && m[0]==2 && m[1]==count && m[2]==~2U);
                    for(unsigned j=3;j<8;++j)assert(!m[j]);
                    for(unsigned j=0;j<n;++j)
                        for(unsigned z=10;z<16;++z)assert(!m[16+j*16+z]);
                    for(unsigned z=16+16*n;z<bytes/4;++z)assert(!m[z]);
                    std::memset(local+image+s.begin*pitch,0,n*pitch);
                    continue;
                }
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
        const bool streams=actual[rank>>3]>=16 && actual[rank>>3]<=128;
        for(unsigned c=0;c<56;++c) {
            if(c>=28 && !(streams && (ep32_roce::ForwardHelper(c) || (SHARED && c>=40)))) continue;
            const unsigned lane=c<28 ? c : c-8;
            DispatchContext ctx{{rank},{c},&profile,2,actual[rank>>3]};
            ctx.relay_read_index=reinterpret_cast<uint8_t*>(folds.data());
            profile.prefix=profile.remote=profile.ahead=profile.markers=marks=0;
            holdTail=(rank&1) && (streams || c<16) && Sim::DirectStripe(remote);
            packedStripes=overlap=0;
            expand_ep32_stripes(ctx,&sim);
            assert(!awaiting && !outstanding);
            if(ctx.num_tokens>=16 && ctx.num_tokens<=128) {
                const unsigned n=(SHARED ? c>=48 : c<8) ? ctx.num_tokens : remote;
                assert(packedStripes==unsigned((SHARED ? c>=40 : c<16) && n>32 && n<=128));
            }
#ifdef DEEPEP_EP32_STAGES
            if (ctx.num_tokens>=16 && ctx.num_tokens<=128) {
                unsigned n=0, localFrames=0;
                const bool wide=SHARED && ctx.num_tokens>32 && remote>32 && remote<=128;
                for(unsigned src:{rank,rank^16U}) {
                    const unsigned count=actual[src>>3];
                    if(!Sim::DirectStripe(count)) continue;
                    for(unsigned t=0;t<count;++t) {
                        unsigned worker=t%32;
                        if(wide && src!=rank) {
                            for(unsigned qp=0;qp<8;++qp) {
                                auto part=ep32_roce::Producer(count,qp,8);
                                if(t<part.begin || t>=part.end) continue;
                                worker=qp+((t-part.begin)%5)*8;
                            }
                        }
                        const unsigned owner=worker<28?worker:worker<32?worker+8:worker+16;
                        if(owner!=c) continue;
                        n+=src!=rank;
                        if(!Sim::SharedFrames(count)) continue;
                        bool hit=false;
                        for(unsigned k=0;k<8;++k)hit|=enabled(t,k) && expertOf(src,t,k)/20==rank;
                        localFrames+=hit;
                    }
                }
                assert(profile.markers==marks+localFrames && profile.ahead==overlap);
                if(n>1) assert(profile.ahead>=n-1);
                assert(profile.remote==n && !profile.prefix);
            } else if (c>=8 && c<16 && remote<=128) {
                auto stripe=ep32_roce::Producer(remote,c%8,8);
                auto n=stripe.end-stripe.begin;
                assert(profile.prefix==(holdTail ? std::min((n+2U)/4U,Sim::kSenderLanes-1) : 0U));
            }
#endif
        }
        for(unsigned i=0;i<16;++i){
            auto* frame=reinterpret_cast<unsigned*>(counts[i]+(rank^16)*20*512);
            unsigned n=actual[(rank^16)>>3];
            for(unsigned j=0;j<20;++j) {
                unsigned expert=(rank/16*16+i)*20+j;
                unsigned frequency=expert>0 && expert<=8*n;
                assert(frame[8*j]==0x3f800000);
                if(Sim::SharedFrames(n)) frequency |= ep32_roce::frameTag;
                assert(frame[8*j+1]==(Sim::DirectStripe(n)?frequency:20*i+j));
            }
            assert(frame[8*20]==(Sim::kRecordCounts ? 0U : 0x3f800000U));
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8);
            unsigned n=actual[src>>3];
            assert(folds[role*8]==n+1);
            bool direct=Sim::DirectStripe(n);
            if (direct && n) {
#ifdef DEEPEP_EP32_STAGES
                assert(folds[role*8+1]==0 && folds[role*8+5]==8);
                assert((folds[role*8+6]&255U)==255U && folds[role*8+7]==1000U);
#else
                for(unsigned i=1;i<8;++i) assert(folds[role*8+i]==0);
#endif
            }
            for(unsigned t=0;t<n;++t) {
                auto* f=folds.data()+ep32_roce::FoldRow(512,role,n,t)/4;
                unsigned mask=0, producers=0;
                bool mirror=false;
                for(unsigned k=0;k<8;++k) {
                    unsigned group=expertOf(src,t,k)/160;
                    bool deliver=direct ? !(role&1) && group/2==rank/16 : group==rank/8;
                    const bool localImage = Sim::SharedFrames(n) && expertOf(src,t,k)/20==rank;
                    assert(seen[src>>3][t][k]==unsigned(enabled(t,k) && deliver && !localImage));
                    if(enabled(t,k)) {
                        mask|=1U<<(((src/8)^group)*8+k);
                        producers|=(expertOf(src,t,k)/20%8)<<(3*k);
                    }
                    mirror|=enabled(t,k) && group==(rank/8^1);
                }
                bool stored=direct || !(role&1) || (mask & (255U<<(role*8)));
                assert(f[8]==(stored?mask:0) && f[9]==(stored?producers:0));
                for(unsigned k=0;k<8;++k) assert(f[k]==(stored && enabled(t,k)?1000+k:0));
                if(!(role&1)) {
                    assert(posted[src>>4][t]==unsigned(!direct && mirror));
                    if(direct && n<=32) {
                        unsigned q=0;
                        while(t>=ep32_roce::Producer(n,q,8).end) ++q;
                        const unsigned j=t-ep32_roce::Producer(n,q,8).begin;
                        auto* packet=reinterpret_cast<unsigned*>(counts[(rank^8)&15]+plan.mirrorDone+((role/2)*8+q)*512);
                        assert(packet[0]==2 && packet[1]==n && packet[2]==~2U);
                        for(unsigned z=0;z<10;++z)assert(f[z]==packet[16+16*j+z]);
                    } else if(direct) {
                        auto image=plan.mirror+(role/2)*512*pitch+t*pitch+d.headerWireOffset;
                        auto* meta=reinterpret_cast<unsigned*>(counts[(rank^8)&15]+image);
                        assert(meta[0]==src && meta[1]==t && meta[3]==1);
                    }
                }
            }
        }
    }
    assert(earlyProbes>0 && staleProbes>0);
}
"""
    source = tmp_path / "expand.cpp"
    source.write_text(test)
    exe = tmp_path / "expand"
    subprocess.run([compiler, f"-DLANES={lanes}", "-std=c++17", "-O2", *(["-DDEEPEP_EP32_STAGES"] if stages else []),
                    f"-DRECORD_COUNTS={int(record_counts)}", f"-DSHARED={int(shared)}", "-I", str(root / "deep_ep/include"), str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True, timeout=10)


@pytest.mark.parametrize("hidden", [3840, 4096])
def test_receiver_runs(tmp_path, hidden):
    """Run the batch writer on contiguous, sparse and aliased frame locations."""
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    src = (root / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()

    def body(start, stop):
        pos = src.index(start)
        return src[pos:src.index(stop, pos)]

    funcs = (body("class ServerDedupPacketTail {", "__aicore__ inline void ReadServerDedupFlags")
             + body("template <class Layout>\n__aicore__ inline __gm__ uint8_t* receiver_slot", "// Reduce the two aligned")
             + body("template <class Layout, bool Batch = false>\n__aicore__ inline void receiver_issue_load",
                    "#ifdef DEEPEP_LL_REFERENCE_PROFILE")
             + body("template <class Layout>\n__aicore__ inline uint32_t prepare_shared_row",
                    "template <class Layout>\n__aicore__ inline void receiver_consume_loaded"))
    model = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <cassert>
#include <cstring>
#include <vector>
using namespace deep_ep;
#define __ubuf__
#define __gm__
#define asc_sync_wait(...) ((void)0)
#define asc_sync_notify(...) ((void)0)
enum {PIPE_MTE2, PIPE_S, PIPE_MTE3};
template<int,int> void Sync(){}
enum class asc_store_l2_cache_mode { NORMAL_FIRST_VICTIM, NOTALLOC_CLEAN };
constexpr auto normal=asc_store_l2_cache_mode::NORMAL_FIRST_VICTIM;
unsigned stores;
void dma(uint8_t* d,const uint8_t* s,unsigned n,unsigned size,unsigned dst,unsigned src){
    for(unsigned i=0;i<n;++i) std::memcpy(d+i*dst,s+i*src,size);
}
#define asc_copy_gm2ub_align(d,s,n,len,a,b,c,mode,src,dst) dma(d,s,n,len,dst,src)
void asc_copy_ub2gm_align(uint8_t* d,const uint8_t* s,unsigned n,unsigned size,
                         asc_store_l2_cache_mode mode,unsigned dst,unsigned src) {
    if (mode==normal) ++stores;
    dma(d,s,n,size,dst,src);
}
namespace math { unsigned align(unsigned n,unsigned a){return (n+a-1)/a*a;} }
constexpr auto compactData() {
    auto data=DispatchServerDedupDataLayout(512,HIDDEN,8,640,EpServerDedupInputMode::SmoothInt8);
    data.dispatchOffset=0;
    return data;
}
constexpr auto d=compactData();
struct Sim {
    using layout_t=Sim;
    static constexpr auto kData=d;
    static constexpr auto kPrepack=[] {
        auto layout=d;
        layout.relayOffset=32*d.tokenStride;
        return ep32_roce::PlanPrepack(layout,128,48);
    }();
    static constexpr bool kSharedFrames=false;
    static constexpr bool kStreamPaired=true,kDedupMode=true,kEp32RankPrepack=true;
    static constexpr unsigned kNumHiddenElems=HIDDEN,kNumMaxTokensPerRank=512,kNumLocalExperts=20;
    static constexpr unsigned kLaneStride=d.tokenStride+64;
    static constexpr bool DirectStripe(unsigned n){return n<=128;}
    struct {uint32_t routes[4096];} workspace;
    struct {struct {alignas(32) uint8_t wire[8*kLaneStride];struct{float sums[128];}probe;}receiver;}buffers;
};
struct DispatchContext {
    struct {unsigned rank=0; uint8_t* data; uint8_t* local_ptr(){return data;}}view;
    unsigned num_tokens=128,window_offset=0;
    uint8_t *expand_x,*dynamic_scales,*token_type,*destination_index;
};
struct ReceiverPhaseState {
    unsigned groupedRows=0, writeRuns=0;
    struct {
        unsigned get_begin(){return 2;}
        unsigned step=28;
        unsigned get_stride(){return step;}
        unsigned get_position(unsigned j){return j;}
    }tasks;
};
template<class T> void prefetch_probe(DispatchContext&,T*,ReceiverPhaseState&,unsigned&) {assert(false);}
""" + funcs + r"""
int main(){
    constexpr unsigned rows=16*56;
    std::vector<uint8_t> slots(Sim::kPrepack.ready),x(rows*HIDDEN),scale(rows*d.scaleBytes),type(rows*4),ids(rows*12);
    DispatchContext c{{0,slots.data()},128,0,x.data(),scale.data(),type.data(),ids.data()};
    ReceiverPhaseState st{};
    // When the metadata arrived with Count, only activation and scale
    // remain. Exercise both single-row and merged transfers. The mirrored
    // frames must stay intact for every other reader.
    for(unsigned n=1;n<=8;++n) for(unsigned holes=0;holes<2;++holes) {
        Sim sim{};
        unsigned order[128]{}, snapshot[16]{};
        st.tasks.step=1;
        st.groupedRows=st.writeRuns=stores=0;
        std::fill(x.begin(),x.end(),0);
        for(unsigned i=0;i<n;++i) {
            unsigned j=i*(holes+1);
            order[(n-1-i)*8+3]=2*i;
            snapshot[2*i]=j;
            for(unsigned b=0;b<d.blockCount;++b) {
                auto* at=slots.data()+j*d.tokenStride+b*512;
                std::memset(at,i+1,480);
                std::memset(at+480,0x5a,32);
            }
        }
        emit_frame_batch(c,&sim,st,order,snapshot,n,n,nullptr);
        assert(stores==2*(holes?n:1) && st.writeRuns==stores/2 && st.groupedRows==n);
        for(unsigned i=0;i<n;++i) {
            unsigned j=i*(holes+1),r=2+j;
            for(unsigned b=0;b<HIDDEN;++b) assert(x[r*HIDDEN+b]==i+1);
            for(unsigned b=0;b<d.scaleBytes;++b) assert(scale[r*d.scaleBytes+b]==i+1);
            for(unsigned b=0;b<d.blockCount;++b) assert(slots[j*d.tokenStride+b*512+480]==0x5a);
            if(holes)assert(!x[(r+1)*HIDDEN]);
        }
    }
    // Normal follower, paired RX and local TX aliases share the same reader.
    for(unsigned origin=0;origin<3;++origin)
    for(unsigned step: {28U,56U}) for(unsigned n=1;n<=8;++n) for(unsigned holes=0;holes<2;++holes){
        st.tasks.step=step;
        Sim sim{};
        st.groupedRows=st.writeRuns=stores=0;
        std::memset(type.data(),0,type.size());
        std::memset(slots.data(),0xee,slots.size());
        auto *sums=sim.buffers.receiver.probe.sums;
        auto* order=reinterpret_cast<unsigned*>(sums);
        unsigned snapshot[16]{};
        unsigned used=0;
        auto frame=[&](unsigned j) {
            if(!origin) return (j+16)*d.tokenStride;
            return (origin==1 ? Sim::kPrepack.rx : Sim::kPrepack.tx)+(127-j)*d.tokenStride;
        };
        for(unsigned i=0;i<n;++i) {
            unsigned id=2*i, j=i*(1+holes), k=i%8;
            snapshot[id]=j;
            order[8*(n-1-i)+3]=id;
            used|=1U<<j;
            // Read the leader's stripped payload but retire only this row.
            unsigned pos=origin ? d.dispatchBytes/d.tokenStride+(origin-1)*128+127-j : j+16;
            if(i&1) sums[8*id]=-float(8*pos+k+1);
            alignas(32) uint8_t data[d.blockCount*480]{};
            std::memset(data,i+9,HIDDEN);
            std::memset(data+d.quantCount,i+32,d.scaleBytes);
            auto* header=reinterpret_cast<unsigned*>(data+d.headerPayloadOffset);
            header[0]=16; header[1]=90+i; header[6]=(1U<<k)|ep32_roce::soloFlag;
            for(unsigned b=0;b<d.blockCount;++b){
                auto* wire=slots.data()+((i&1)?frame(j):j*d.tokenStride)+b*512;
                std::memcpy(wire,data+480*b,480);
                std::memset(wire+480,1,32);
                std::memset(slots.data()+j*d.tokenStride+512*b+480,1,32);
            }
        }
        emit_receive_batch(c,&sim,st,order,snapshot,n,n);
        assert(stores==4*(holes?n:1));
        assert(st.groupedRows==n && st.writeRuns==stores/4);
        for (unsigned j=0;j<16;++j) {
            unsigned bit=step==28 ? ep32_roce::SoloIndex(j) : j;
            assert(((sim.workspace.routes[ep32_roce::soloBase+bit/32]>>(bit%32))&1U)==((used>>j)&1U));
        }
        for(unsigned r=0;r<rows;++r) {
            bool live=r%step==2 && ((used>>(r/step))&1);
            assert(reinterpret_cast<unsigned*>(type.data())[r]==unsigned(live));
            if(!live)continue;
            unsigned j=r/step, i=j/(1+holes);
            auto* triple=reinterpret_cast<unsigned*>(ids.data())+3*r;
            assert(triple[0]==16 && triple[1]==90+i && triple[2]==i%8);
            for(unsigned b=0;b<HIDDEN;++b)assert(x[r*HIDDEN+b]==i+9);
            for(unsigned b=0;b<d.scaleBytes;++b)assert(scale[r*d.scaleBytes+b]==i+32);
            for(unsigned b=0;b<d.blockCount;++b) {
                assert(!slots[j*d.tokenStride+b*512+480]);
                if(i&1)assert(slots[frame(j)+b*512+480]==1);
            }
        }
    }
}
"""
    source = tmp_path / "receive.cpp"
    source.write_text(model)
    exe = tmp_path / "receive"
    subprocess.run([compiler, "-std=c++17", "-DDEEPEP_EP32_STAGES", f"-DHIDDEN={hidden}", "-O2", "-I", str(root / "deep_ep/include"),
                    str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True, timeout=10)


def test_streaming_count_and_probe(tmp_path):
    """Append real device mappings with stale Count tickets and unresolved aliases."""
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    src = (root / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()

    def part(start, stop):
        pos = src.index(start)
        return src[pos:src.index(stop, pos)]

    device = ("struct ServerDedupReceiveTasks {\n" + part("    __aicore__ inline void bind(uint32_t first", "/**")
              + part("struct ReceiverPhaseState {", "struct ReceiverProbeResult")
              + part("template <class Layout>\n__aicore__ inline void issue_probe",
                     "template <class Layout>\n__aicore__ inline ReceiverProbeResult")
              + part("template <uint32_t Groups, uint32_t Capacity, uint32_t Stride>",
                     "__simt_vf__ __launch_bounds__(128) inline void GatherTaskRows"))
    model = r"""
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#define __aicore__
#define __ubuf__
#define __gm__
#define __simt_vf__
#define __launch_bounds__(...)
#define dim3 unsigned
namespace math { using std::min; }
enum { PIPE_S, PIPE_V, PIPE_MTE2, PIPE_MTE3 };
template<int,int> void Sync(){}
struct { unsigned x; } threadIdx;
template<auto Fn, class... A> void asc_vf_call(unsigned n, A... args) {
    for(threadIdx.x=0;threadIdx.x<n;++threadIdx.x) Fn(args...);
}
struct Profile { template<int> void Mark(){} template<int> void Value(unsigned){} void Detail(unsigned,unsigned){} };
struct DispatchContext {
    struct {unsigned index;} core;
    struct {unsigned rank=23; bool is_rdma(){return true;}} view;
    unsigned magic=91,num_tokens=32;
    uint8_t* send_counts;
    Profile* profile;
};
struct Sim {
    using layout_t=Sim;
    static constexpr unsigned kNumExperts=640,kNumVecCores=56,kNumMaxRoutes=4096,kNumMaxTokensPerRank=512,kNumProbeBatch=16;
    struct Data {unsigned blockCount;};
    static constexpr Data kData{9};
    struct CountLayout {unsigned prefixStride;};
    static constexpr CountLayout kCountLayout{2560};
    struct {
        unsigned routes[4096];
        struct {
            struct {int32_t prefix[640]; unsigned task_pos[4682],pending_idx[4682];} receiver;
            struct {unsigned dense[640];} count;
        } phases;
    } workspace;
    struct {struct {struct {unsigned snapshot[16];float flags[16*9*8];}probe;}receiver;}buffers;
};
void AddPrefixBase(unsigned* p, unsigned bias){for(int i=0;i<128;++i)p[i]+=bias;}
void Store(uint8_t* d, unsigned* s, unsigned n){std::memcpy(d,s,n);}
unsigned gm[640+40], visible, visits;
void Load(void* d, uint8_t* s, unsigned n) {
    const unsigned off=(s-reinterpret_cast<uint8_t*>(gm))/4;
    if(off<640) {
        assert(off+n/4<=128*visible);
    } else {
        // A late, unrelated group must not delay the first output.
        assert(++visits<16);
        if(visible<5) ++visible;
    }
    std::memcpy(d,s,n);
    if(off>=640)
        for(unsigned i=(off-640)/8;i<5;++i)
            if(i>=visible) reinterpret_cast<unsigned*>(d)[8*i-(off-640)+1]=0;
}
template<class T> unsigned receiver_slot(DispatchContext&,Sim*,T& st,unsigned j){return st.tasks.get_position(j);}
void ReadServerDedupFlags(unsigned row,unsigned,float* p,bool){*p=float(row);}
""" + device + r"""
int main(){
    for(unsigned scenario=0;scenario<6;++scenario) {
        std::vector<unsigned> truth;
        unsigned prefix[640],publicCounts[640]{};
        for(unsigned g=0;g<5;++g){
            auto* ticket=gm+640+8*g;
            unsigned n=0;
            for(unsigned i=0;i<128;++i) {
                unsigned rows=scenario==0 ? (i%13==0) : scenario==1 ? (i==127 && g==4 ? 512 : 0)
                    : scenario==2 ? 0 : scenario==3 ? ((i+g)%7==0 ? 9 : 1)
                    : scenario==4 ? (g%2==0 ? 1 : 0) : (g==1 || g==4 ? 512 : 0);
                for(unsigned j=0;j<rows;++j) {
                    if(n<5)ticket[3+n]=(j<<7)|i;
                    ++n;
                    truth.push_back((((i+23)%32)*20+4*g+i/32)*512+j);
                }
                gm[128*g+i]=n;
                prefix[128*g+i]=truth.size();
            }
            ticket[0]=91;ticket[1]=~91U;ticket[2]=n;
        }
        std::vector<unsigned> seen(truth.size());
        for(unsigned core=0;core<56;++core) {
            Sim ub{}; Profile profile; DispatchContext ctx{};
            ctx.profile=&profile;ctx.send_counts=reinterpret_cast<uint8_t*>(publicCounts);ctx.core.index=core;
            if(core>=28 && core<33) std::copy_n(gm+128*(core-28),128,ub.workspace.phases.count.dense);
            ReceiverPhaseState st{};
            st.receiver=(core+28)%56;
            visible=visits=0;
            auto* data=reinterpret_cast<uint8_t*>(gm);
            extend_receive(ctx,&ub,st,data,true);
            auto& t=st.tasks;
            if(scenario==3 && core==28)assert(st.groups==1 && t.get_count()>1);
            while(st.groups<5) {
                // One pending alias survives while new groups become available.
                if(t.get_pending_count()>1){
                    unsigned j=t.get_pending_index(1);
                    assert(t.get_position(j)==truth[st.receiver+j*56]);
                    ++seen[st.receiver+j*56];
                    t.remove_pending(1);
                }
                extend_receive(ctx,&ub,st,data,false);
            }
            unsigned scan=0;
            while(t.get_pending_count()) {
                auto& p=ub.buffers.receiver.probe;
                unsigned n=std::min(8U,t.get_pending_count());
                if(!st.prefetched)issue_probe(ctx,&ub,st,0,n);
                auto* saved=p.snapshot+st.bank;
                unsigned batch[8];
                for(unsigned i=0;i<n;++i) {
                    batch[i]=saved[i];
                    assert(p.flags[i*72]==truth[st.receiver+56*batch[i]]);
                }
                for(unsigned i=n;i;--i)t.remove_pending(i-1);
                prefetch_probe(ctx,&ub,st,scan);
                for(unsigned i=0;i<n;++i) {
                    assert(saved[i]==batch[i]);
                    ++seen[st.receiver+56*saved[i]];
                }
            }
        }
        for(unsigned n:seen)assert(n==1);
        assert(std::equal(prefix,prefix+640,publicCounts));
    }
}
"""
    source = tmp_path / "stream.cpp"
    source.write_text(model)
    exe = tmp_path / "stream"
    subprocess.run([compiler, "-std=c++17", "-O2", "-fsanitize=undefined", "-DDEEPEP_EP32_STAGES",
                    str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True, timeout=10)
