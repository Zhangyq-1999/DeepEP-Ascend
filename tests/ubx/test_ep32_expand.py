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
#define __gm__
#define __simt_vf__
#define __launch_bounds__(n)
#define __popc __builtin_popcount
#define dim3 unsigned
struct {unsigned x;} threadIdx;
template<auto Kernel, class... Args>
void asc_vf_call(unsigned workers, Args... args) {
    for(threadIdx.x=0;threadIdx.x<workers;++threadIdx.x) Kernel(args...);
}
#define asc_sync_notify(...) ((void)0)
#define asc_sync_wait(...) ((void)0)
#define asc_copy_gm2ub_align(d,s,n,len,a,b,c,mode,src,dst) do { \
    for(unsigned rep=0; rep<(n); ++rep) std::memcpy((d)+rep*(dst),(s)+rep*(src),(len)); \
} while(0)
#define asc_copy_ub2gm_align(d,s,n,len,mode,dst,src) do { \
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
    static constexpr bool kPairCount=true;
    static constexpr unsigned kNumTopk=8;
    static constexpr bool DirectStripe(unsigned n) {return n<=128;}
    struct {uint32_t routes[512*8]; alignas(32) uint8_t phases[16384];} workspace;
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
alignas(32) uint8_t counts[16][plan.end];
struct View {
    unsigned rank, num_ranks=32;
    uint8_t* local_ptr(){return local;}
    uint8_t* peer_ptr(unsigned r){assert((rank>>4)==(r>>4));return counts[r&15];}
};
enum {PIPE_MTE2, PIPE_MTE3, PIPE_S, PIPE_V};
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
    uint8_t* relay_read_index=nullptr;
};
struct CountPhaseState {};
void count_slots(DispatchContext& ctx, Sim* sim, CountPhaseState&, uint32_t* out, unsigned start,
                 unsigned n, bool, bool) {
    assert(ctx.num_tokens<=128);
    for(unsigned i=0;i<n;++i) {
        out[8*i]=0x3f800000; out[8*i+1]=(start+i)%320;
        for(unsigned j=0;j<8*ctx.num_tokens;++j)
            assert(sim->workspace.routes[j]==j+1);
    }
}
unsigned seen[4][512][8], posted[2][512], actual[4], packets[2][512];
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
            if(first) assert(off==DispatchServerDedupDispatchOffset(d,src,peer,expertOf(src,t,j)%20,t,32,20,512));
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
""" + function + r"""
int main() {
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
    const unsigned batches[][4]={{1,1,1,1},{0,0,1,0},{7,13,23,31},{512,1,449,33},{32,128,64,129},{3,2,8,16}};
    for(const auto& batch:batches) for(unsigned rank: {0U,7U,8U,14U,16U,23U,24U,30U}) {
        std::copy(batch,batch+4,actual);
        std::memset(packets,0,sizeof(packets));
        std::memset(seen,0,sizeof(seen));
        std::vector<unsigned> folds(ep32_roce::FoldLane(512,4,0)/4,0xccccccccU);
        std::memset(posted,0,sizeof(posted));
        std::fill(arena.begin(),arena.end(),0);
        local=arena.data();
        for(auto& buffer:counts) std::memset(buffer,0,32*20*512);
        auto* ids=reinterpret_cast<unsigned*>(local+plan.routeRx);
        for(unsigned j=0;j<128*8;++j) ids[j]=j+1;
        for(unsigned i=0;i<320;++i){
            auto* record=reinterpret_cast<unsigned*>(local+plan.end+8*Sim::kPairCountBytes+i*32);
            record[0]=0x3f800000; record[1]=i;
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8), count=actual[src>>3];
            auto image=role&1 ? plan.mirror+(role/2)*512*pitch : role ? plan.rx : plan.tx;
            for(unsigned t=0;t<count;++t) {
                if ((role&1) && Sim::DirectStripe(count)) {
                    auto* f=reinterpret_cast<unsigned*>(local+image+t*64);
                    for(unsigned k=0;k<8;++k) if(enabled(t,k)) {
                        auto peer=expertOf(src,t,k)/20;
                        f[k]=1000+k;
                        f[8]|=1U<<(((peer^src)/8)*8+k);
                        f[9]|=(peer%8)<<(k*3);
                    }
                    continue;
                }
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
                if(role==2 && Sim::DirectStripe(count)) {
                    if(q<count) {m[8]=2;m[9]=count;m[10]=~2U;}
                    if(q) continue; // route metadata arrives only on QP zero
                }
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
            ctx.relay_read_index=reinterpret_cast<uint8_t*>(folds.data());
            expand_ep32_stripes(ctx,&sim);
        }
        for(unsigned i=0;i<16;++i){
            auto* frame=reinterpret_cast<unsigned*>(counts[i]+(rank^16)*20*512);
            for(unsigned j=0;j<20;++j) assert(frame[8*j+1]==20*i+j);
            assert(frame[8*20]==0x3f800000);
        }
        for(unsigned role=0;role<4;++role) {
            unsigned src=rank^(role*8);
            unsigned n=actual[src>>3];
            assert(folds[role*8]==n+1);
            bool direct=Sim::DirectStripe(n);
            for(unsigned t=0;t<n;++t) {
                auto* f=folds.data()+ep32_roce::FoldRow(512,role,n,t)/4;
                unsigned mask=0, producers=0;
                bool mirror=false;
                for(unsigned k=0;k<8;++k) {
                    unsigned group=expertOf(src,t,k)/160;
                    bool deliver=direct ? !(role&1) && group/2==rank/16 : group==rank/8;
                    assert(seen[src>>3][t][k]==unsigned(enabled(t,k) && deliver));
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
                    if(direct) {
                        auto image=plan.mirror+(role/2)*512*pitch+t*64;
                        auto* meta=reinterpret_cast<unsigned*>(counts[(rank^8)&15]+image);
                        assert(std::equal(meta,meta+10,f));
                    }
                }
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


def test_paired_count_records(tmp_path):
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    code = (root / "deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp").read_text()
    start = code.index("inline void EmitPairCounts")
    function = code[start:code.index("\n}", start) + 2]
    source = tmp_path / "count.cpp"
    source.write_text(r"""
#include <cassert>
#include <cstdint>
#include <initializer_list>
#define __ubuf__
struct { unsigned x; } threadIdx;
""" + function + r"""
int main() {
    uint16_t hist[128] = {};
    uint32_t counts[322];
    for (auto& x:counts) x=~0U;
    for(unsigned n: {0U, 1U, 32U, 512U}) {
        for(unsigned i=1;i<=40;++i) hist[i] = (n*i) % 513;
        for(threadIdx.x=0;threadIdx.x<64;++threadIdx.x) EmitPairCounts(counts,hist);
        for(unsigned i=0;i<320;++i)
            assert(counts[i] == (i%8==0 ? 0x3f800000U : i%8==1 ? hist[i/8+1] : 0U));
        assert(counts[320]==~0U && counts[321]==~0U);
    }
}
""")
    exe = tmp_path / "count"
    subprocess.run([compiler, "-std=c++17", str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)


def test_local_fm_delivery(tmp_path):
    """Replay actual UBMem and UDMA peer selection including repeated tokens."""
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    code = (root / "deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp").read_text()
    start = code.index("    __aicore__ inline void CopyRows")
    end = code.index("    // The paired card can forward", start)
    source = tmp_path / "fanout.cpp"
    source.write_text(r"""
#include <algorithm>
#include <cstdint>
#include <cassert>
#include <cstring>
#define __gm__
#define __ubuf__
#define __aicore__
#define DEEPEP_EP32_STAGES
#define asc_copy_gm2ub_align(dst,src,n,size,...) std::memcpy(dst,src,size)
#define asc_copy_ub2gm_align(dst,src,n,size,...) std::memcpy(dst,src,size)
#define asc_sync_notify(...) ((void)0)
#define asc_sync_wait(...) ((void)0)
using event_t=unsigned;
namespace math {using std::min;}
constexpr unsigned stride=64;
struct View {
    unsigned rank;
    uint8_t dst[32][64*stride];
    uint8_t* peer_ptr(unsigned r){return dst[r];}
};
struct Fanout {
    struct {View view; unsigned window_offset; struct {unsigned index;} core;} ctx;
    struct {unsigned dispatchOffset;} data;
    struct UB {struct {struct {uint8_t wire[2*stride];} sender;} buffers;} scratch, *ub=&scratch;
    static constexpr unsigned qps=8,depth=8,batch=8;
    unsigned self=0, fm=0, issued[32]={};
    void Send(unsigned p,uint8_t* src,uint32_t* list,unsigned n) {
        assert((p>>3)==(ctx.view.rank>>3));
        assert((p^ctx.view.rank)>(ctx.core.index<8 ? 2U:0U));
        issued[p]+=n;
        for(unsigned j=0;j<n;++j)
            std::memcpy(ctx.view.dst[p]+(list[j]>>9)*stride,src+(list[j]&511)*stride,stride);
    }
""" + code[start:end] + r"""
};
int main(){
    uint8_t src[64*stride];
    for(unsigned t=0;t<64;++t) std::memset(src+t*stride,t+1,stride);
    for(unsigned rank=0;rank<32;++rank) for(unsigned core=0;core<24;++core) {
        Fanout f{};
        f.ctx.view.rank=rank;
        f.ctx.core.index=core;
        unsigned list[512]={},sizes[8],slot=0,busy=0;
        for(unsigned i=0;i<8;++i){
            sizes[i]=(rank*3+i*7+core)%19;
            for(unsigned j=0;j<sizes[i];++j) list[64*i+j]=(j<<9)+(j/2+i);
        }
        f.Serve(src,list,sizes,16,slot,busy);
        unsigned direct=0;
        for(unsigned i=0;i<8;++i){
            unsigned p=(rank&~7u)|i;
            bool viaMte=(rank^p)<=(core<8 ? 2U : 0U);
            if(viaMte && p!=rank) direct+=sizes[i];
            assert(f.issued[p]==(viaMte ? 0 : sizes[i]));
            for(unsigned j=0;j<sizes[i];++j)
                assert(!std::memcmp(f.ctx.view.dst[p]+stride*j,src+(j/2+i)*stride,stride));
        }
        assert(f.self==sizes[rank&7] && f.fm==direct);
    }
}
""")
    exe = tmp_path / "fanout"
    subprocess.run([compiler, "-std=c++17", "-O2", str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
