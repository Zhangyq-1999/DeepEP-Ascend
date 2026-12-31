"""Exercise the short Dispatch device functions with host warp and DMA substitutes."""

from pathlib import Path
import shutil
import subprocess

import pytest


def test_shared_frames(tmp_path):
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    inc = root / "deep_ep/include"
    impl = inc / "deep_ep/impls/ep"
    dispatch = (impl / "dispatch.hpp").read_text()
    urma = (impl / "dispatch_ep32_urma.hpp").read_text()

    def function(src, name):
        start = src.index("inline void " + name + "(")
        return src[start:src.index("\n}", start) + 2] + "\n"

    # Run each workgroup phase to completion, then the next. Each warp
    # executes lanes in order so shfl_up can use the earlier lanes' values.
    hits = function(urma, "CountHits")
    hits = hits.replace("const uint32_t i = threadIdx.x, lane = i & 31U;", "for(unsigned i=0;i<256;++i) {")
    hits = hits.replace("asc_syncthreads();", "} for(unsigned i=0;i<256;++i) {", 1)
    hits = hits.replace("asc_syncthreads();", "} for(unsigned i=0;i<256;++i) { unsigned lane=i&31;")
    hits = hits.replace("uint32_t bits = masks[e * 32U + lane];", """
        threadIdx.x=lane;
        step_id=e*5;
        warp_total=0;
        for(unsigned j=0;j<32;++j) warp_total+=__popc(masks[e*32+j]);
        uint32_t bits=masks[e*32+lane];""")
    code = r"""
#include <deep_ep/common/compiled.hpp>
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>
using namespace deep_ep;
using namespace deep_ep::ep32_roce;
#define __ubuf__
#define __gm__
#define __popc __builtin_popcount
#define dim3 unsigned
struct {unsigned x;} threadIdx;
unsigned step_id, warp_total, history[320][32], votes[6], ballot_id;
uint32_t asc_ballot(bool b) {
    unsigned mask = votes[ballot_id++];
    assert(b==bool(mask&(1U<<threadIdx.x)));
    return mask;
}
unsigned asc_shfl_up(unsigned x,unsigned hop,int) {
    auto* v=history[step_id++];
    unsigned lane=threadIdx.x;
    v[lane]=x;
    return lane<hop?x:v[lane-hop];
}
bool routeTest=true;
unsigned broadcastTotal(unsigned x,int lane) {
    assert(lane==31);
    if(threadIdx.x==31) assert(x==warp_total);
    return warp_total;
}
// XOR shuffle for the shared-header warp. Reconstruct each incoming
// subtree from the rank bits before its merge.
unsigned dest[32];
unsigned asc_shfl(unsigned bits,int peer,int width) {
    if(!routeTest)return broadcastTotal(bits,peer);
    const unsigned i=threadIdx.x, hop=i^unsigned(peer);
    assert(width==32 && (hop==1 || hop==2 || hop==4));
    unsigned own=0,other=0;
    for(unsigned j=0;j<hop;++j) {
        own|=dest[i^j];
        other|=dest[peer^j];
    }
    assert(bits==own);
    return other;
}
void asc_atomic_or(unsigned* ptr,unsigned v) { *ptr |= v; }
// UB byte offset 0 is valid on the device. Model the Count scratch
// left there so host nullptr semantics cannot hide an unintended read.
uint32_t countScratch[4688*8];
template<class T> T* simtArg(T* ptr) { return ptr ? ptr : reinterpret_cast<T*>(countScratch); }
template<class T> T simtArg(T value) { return value; }
template<auto Fn, class... Args> void asc_vf_call(unsigned n,Args... args) {
    for(threadIdx.x=0;threadIdx.x<n;++threadIdx.x) {
        step_id=ballot_id=0;
        Fn(simtArg(args)...);
    }
}
"""
    code += "template<bool Wire>\n" + hits + "}\n"
    code += "template<unsigned Local,bool SlotPlanes>\n" + function(urma, "RouteHeaders")
    code += function(dispatch, "ScanFourExperts")
    code += "template<unsigned Local,unsigned Capacity,class Task=uint32_t>\n" + function(dispatch, "ExpandHits")
    code += "template<unsigned Blocks>\n" + function(urma, "ProbeImages")
    code += function(dispatch, "GatherTaskRows")
    code += function(dispatch, "InitPendingRows")
    code += function(dispatch, "DecodeFrameRows")
    code += r"""
namespace math { using std::min; }
enum {PIPE_MTE2,PIPE_MTE3,PIPE_V,PIPE_S};
template<int,int> void Sync() {}
void Load(void* d,uint8_t* s,unsigned bytes,unsigned n=1,unsigned gap=0) {
    for(unsigned j=0;j<n;++j)
        std::memcpy((uint8_t*)d+j*((bytes+31)&~31U),s+j*(gap+bytes),bytes);
}
void Store(uint8_t* d,const void* s,unsigned bytes,unsigned n=1) {
    for(unsigned i=0;i<n;++i)
        std::memcpy(d+i*bytes,(const uint8_t*)s+i*((bytes+31)&~31U),bytes);
}
void Fill(uint32_t* d,unsigned v,unsigned n){std::fill_n(d,n,v);}
void AddPrefixBase(unsigned* p,unsigned v){for(unsigned i=0;i<128;++i)p[i]+=v;}
struct Profile { template<int>void Mark(){} };
struct DispatchContext {
    Profile* profile;
    unsigned magic=0x12345678, num_tokens=32,window_offset=0;
    uint8_t *destination_index, *token_type, *send_counts;
    uint8_t* relay_read_index;
    struct {uint8_t* base;uint8_t* local_ptr(){return base;}} view;
};
struct ReceiverPhaseState {
    unsigned receiver,frameMode=0,groups=0;
    bool inlineMap=false;
    struct {
        unsigned first,step,n;
        unsigned get_begin(){return first;}
        void bind(unsigned f,unsigned s,unsigned count,unsigned*,unsigned*) {
            first=f;step=s;n=count;
            assert(n<=4682);
        }
    } tasks;
};
struct Shape {
    using layout_t=Shape;
    static constexpr unsigned kNumExperts=640,kNumVecCores=56,kNumRecvCores=28,kNumRouteBytes=16384;
    static constexpr unsigned kGroupBytes=128*512*4,kNumMaxTokensPerRank=512,kRowMap=0,kGroupTickets=0;
    static bool JointReceive(unsigned n){return n>=16&&n<=128;}
    struct Layout {unsigned prefixStride;};
    static constexpr Layout kCountLayout{0};
    struct {
        unsigned routes[4096];
        struct {
            struct {unsigned task_pos[4688],pending_idx[4688];} receiver;
            struct {unsigned dense[640];} count;
        } phases;
    } workspace;
};
"""
    code += "template<class Layout>\n" + function(dispatch, "receive_frame_rows")
    code += r"""
int main() {
    std::mt19937 rnd(67);
    for(unsigned pass=0;pass<128;++pass) {
        int32_t ids[32];
        float weights[32]{},saved[32]{};
        unsigned mask[4]{},heads[128]{},directory[40]{};
        std::fill_n(votes,6,0U);
        for(unsigned i=0;i<32;++i) {
            unsigned peer=pass==0 ? 31U : rnd()%32;
            bool valid=pass!=1 && (pass==0 || rnd()%4!=0);
            ids[i]=valid?int(20*peer+rnd()%20):-1;
            weights[i]=float(i+1);
            dest[i]=valid?1U<<peer:0;
            if(valid) {
                votes[0]|=1U<<i;
                votes[1+peer/8]|=1U<<i;
            }
            if((unsigned(ids[i])/20)&16U) votes[5]|=1U<<i;
        }
        asc_vf_call<RouteHeaders<20,true>>(32,ids,static_cast<uint16_t*>(nullptr),weights,saved,mask,heads,
                                         0U,0U,4U,directory,55U,64U,0U,1U);
        for(unsigned t=0;t<4;++t) {
            unsigned expected=0;
            for(unsigned i=8*t;i<8*t+8;++i) {
                expected|=dest[i];
                assert(saved[i]==(ids[i]>=0 ? weights[i] : 0.0f));
            }
            assert(heads[32*t+2]==expected && mask[t]==((votes[0]>>(8*t))&255U));
        }
        for(auto v:directory)assert(v==0U);
    }
    routeTest=false;
    bool used[32*128]{};
    for(unsigned source=0;source<32;++source) for(unsigned t=0;t<128;++t) {
        const unsigned slot=FrameRow(source,t);
        assert(slot<4096 && slot/1024==t/32 && !used[slot]);
        used[slot]=true;
        for(unsigned k=0;k<8;++k) {
            const unsigned p=FrameTask(source,t*8+k);
            assert(IsFrame(p)&&((p>>10)&31)==source&&((p>>3)&127)==t&&(p&7)==k);
        }
    }
    // Masked K entries, repeated IDs, wire packing across 15-record
    // boundaries, and dense bins beyond the inline capacity.
    for (unsigned n : {16,31,32,64,96,127,128}) {
        int32_t ids[1024];
        uint32_t records[80*8],masks[4096];
        for (unsigned i=0;i<n*8;++i) ids[i]=i%11==0?-1:(i%5==0?9:8+rnd()%640);
        for (bool wire : {false,true}) {
            if(wire) CountHits<true>(ids,masks,records,n*8,8,40);
            else CountHits<false>(ids,masks,records,n*8,8,40);
            bool spill=false;
            for(unsigned e=0;e<40;++e) {
                const auto* record=records+(wire?CountWireRecordOffset(e)/4:e*8);
                unsigned count=0;
                for(unsigned j=0;j<1024;++j) {
                    bool live=j<n*8 && ids[j]==int(8+e);
                    assert(bool(masks[e*32+j/32]&(1U<<(j%32)))==live);
                    if(live) {
                        if((record[1]&~frameTag)<=inlineHits)
                            assert(reinterpret_cast<const uint16_t*>(record+2)[count]==j);
                        ++count;
                    }
                }
                assert(record[0]==0x3f800000 && record[1]==(frameTag|count));
                spill|=count>inlineHits;
            }
            assert(masks[40*32]==unsigned(spill));
        }
    }
    for(unsigned mode:{frameTag,mixedTag}) {
        for(unsigned pass=0;pass<4;++pass) {
            uint32_t dense[128],inbox[1024]{},masks[4096]{},ticket[8]{};
            int64_t totals[4]{};
            std::vector<unsigned> expected;
            std::fill_n(votes,4,0U);
            for(unsigned i=0;i<128;++i) {
                const unsigned src=i%32, bucket=((src+3)%32)*20+4+i/32;
                const bool shared=mode==frameTag||src%2;
                votes[1+!shared]|=1U<<(i/4);
                const unsigned n=pass==0?0:pass==1?rnd()%19:pass==2?512:1;
                if(shared&&n>inlineHits) votes[3]|=1U<<(i/4);
                inbox[8*i]=0x3f800000U;
                inbox[8*i+1]=dense[i]=n|(shared?frameTag:0U);
                for(unsigned j=0;j<n;++j) {
                    const unsigned k=j*2+1;
                    if(n<=inlineHits) reinterpret_cast<uint16_t*>(inbox+i*8+2)[j]=k;
                    else masks[i*32+k/32]|=1U<<(k%32);
                    expected.push_back(shared?FrameTask(src,k):bucket*512+j);
                }
            }
            unsigned pending=0;
            for(unsigned k=0;k<128;k+=13) {
                inbox[8*k]=0;
                votes[0]=1U<<(k/4);
                asc_vf_call<ScanFourExperts>(32,dense,totals,ticket,173U,false,inbox,&pending);
                assert(pending==votes[0] && !ticket[0]);
                inbox[8*k]=0x3f800000U;
            }
            votes[0]=0;
            asc_vf_call<ScanFourExperts>(32,dense,totals,ticket,173U,false,inbox,&pending);
            assert(!pending && ticket[2]==(mode|expected.size()) && ticket[3]==votes[3]);
            if(mode==frameTag && expected.size()<=inlineRows) {
                uint16_t words[inlineRows]{};
                asc_vf_call<ExpandHits<20,512,uint16_t>>(128,inbox,dense,masks,words,3U,1U,0U,expected.size());
                for(unsigned j=0;j<expected.size();++j)assert((frameTag|words[j])==expected[j]);
            }
            std::vector<unsigned> actual(expected.size());
            for(unsigned start=0;start<expected.size();start+=4096)
                asc_vf_call<ExpandHits<20,512>>(128,inbox,dense,masks,actual.data()+start,3U,1U,
                    start,std::min<unsigned>(start+4096,expected.size()));
            assert(actual==expected);
        }
    }
    // One missing 512 B fragment or either stale generation half blocks
    // only the affected row, even after pending-list swaps.
    for(bool mixed:{false,true}) for(unsigned n=1;n<=16;++n) for(unsigned stale=0;stale<18;++stale) {
        uint32_t flags[16*9*8]{},positions[16],snapshot[16];
        float sums[128]{};
        const unsigned epoch=0x89abcdefU;
        votes[0]=votes[1]=votes[2]=0;
        for(unsigned i=0;i<n;++i) {
            snapshot[i]=15-i;
            const bool image=!mixed||i%3;
            positions[15-i]=image?FrameTask(15,1023):i;
            bool ready=true,keep=true;
            if(image) {
                for(unsigned b=0;b<9;++b) {
                    auto* f=flags+(9*i+b)*8;
                    f[2]=GenerationWord(epoch);f[4]=GenerationWord(epoch>>16);
                    if(i==n-1 && b==stale/2) {
                        f[2+2*(stale%2)]^=128;
                        votes[0]|=1U<<(2*i+b%2);
                        ready=false;
                    }
                }
            } else {
                sums[i*8]=i%2?-4.0f:72.0f;
                keep=i%2;
            }
            if(ready) votes[1]|=1U<<i;
            if(ready&&keep) votes[2]|=1U<<i;
        }
        asc_vf_call<ProbeImages<9>>(32,flags,sums,positions,snapshot,n,epoch,mixed);
        auto* out=reinterpret_cast<unsigned*>(sums);
        assert(out[1]==votes[1]&&out[2]==votes[2]);
        unsigned j=0;
        for(unsigned i=n;i--;) if(votes[1]&(1U<<i)) assert(out[(j++)*8+3]==i);
    }
    Profile profile;
    Shape ub{};
    DispatchContext ctx{&profile};
    uint32_t prefix[640]{},tickets[5*128]{};
    std::vector<unsigned> maps(5*Shape::kGroupBytes/4);
    std::vector<uint8_t> solo(FoldLane(512,4,0)+SoloBytes(131072),0xff);
    ctx.view.base=(uint8_t*)maps.data(); ctx.send_counts=(uint8_t*)prefix;ctx.relay_read_index=solo.data();
    std::fill_n(countScratch,4688*8,0x3f800000U);
    for(unsigned bs:{1,32,64,128,512}) for(unsigned mode:{frameTag,mixedTag}) {
        const bool joint=Shape::JointReceive(bs);
        if(!joint&&mode==frameTag) continue;
        ctx.num_tokens=bs;
        unsigned sizes[]={0,240,241,mode==mixedTag?65536U:32000U,47};
        unsigned total=0;
        for(unsigned g=0;g<5;++g) {
            auto* t=tickets+g*(joint?128:8);
            t[0]=ctx.magic;t[1]=~ctx.magic;t[2]=mode|sizes[g];t[3]=total;
            for(unsigned i=0;i<sizes[g];++i) {
                const unsigned row=total+i;
                if(mode==frameTag && sizes[g]<=inlineRows) {
                    reinterpret_cast<uint16_t*>(t+8)[i]=row&32767U;
                    maps[g*Shape::kGroupBytes/4+i]=0xdeadbeefU;
                } else maps[g*Shape::kGroupBytes/4+i]=(mode==frameTag || row%2)
                    ? FrameTask((row>>10)&31U, row&1023U) : row;
            }
            total+=sizes[g];
        }
        std::vector<unsigned> seen(total),triples(3*total,~0U),types(total,~0U);
        ctx.destination_index=(uint8_t*)triples.data();
        ctx.token_type=(uint8_t*)types.data();
        for(unsigned lane=0;lane<(joint?56U:28U);++lane) {
            ReceiverPhaseState st{lane};
            receive_frame_rows(ctx,&ub,st,(uint8_t*)tickets,joint?nullptr:tickets);
            assert(st.inlineMap==(mode==frameTag && sizes[lane%5]<=inlineRows));
            auto& rx=ub.workspace.phases.receiver;
            for(unsigned i=0;i<st.tasks.n;++i) {
                const unsigned row=st.tasks.first+i*st.tasks.step;
                assert(row<total && !seen[row]++);
                const unsigned expected=(mode==frameTag || row%2) ? frameTag|(row&32767U) : row;
                assert(rx.pending_idx[i]==i && rx.task_pos[i]==expected);
                if(st.inlineMap) {
                    assert(triples[3*row]==((row>>10)&31U) && triples[3*row+1]==((row>>3)&127U));
                    assert(triples[3*row+2]==(row&7U) && types[row]==1);
                } else assert(types[row]==~0U);
            }
        }
        assert(std::all_of(seen.begin(),seen.end(),[](unsigned v){return v==1;}));
        if(mode==frameTag)
            for(unsigned i=0;i<SoloBytes(total);++i) assert(!solo[FoldLane(512,4,0)+i]);
    }
}
"""
    cpp = tmp_path / "frames.cpp"
    cpp.write_text(code)
    exe = tmp_path / "frames"
    subprocess.run([cxx, "-std=c++17", "-O2", "-fsanitize=undefined", f"-I{inc}", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
