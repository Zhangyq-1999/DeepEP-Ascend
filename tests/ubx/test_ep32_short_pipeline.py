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
uint32_t seq, votes[32], shfl[6][32];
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
void asc_atomic_or(uint32_t* dst, uint32_t bits) { *dst |= bits; }
namespace WaveCodec {
struct Row { static inline uint32_t payload = 8192; };
constexpr uint32_t rawFrames = 17, firstFrame = 12, body = 5704;
constexpr uint32_t FrameLength(uint32_t bytes) { return FrameCount(bytes); }
}
"""
    source += function(dispatch, "ScanFourExperts")
    source += "template<uint32_t Groups, uint32_t Capacity, uint32_t Stride>\n"
    source += function(dispatch, "MapRelativeRows")
    source += function(combine, "StampFrames") + function(combine, "UnstampFrames")
    source += function(combine, "DescribeBatch") + function(combine, "RestorePair")
    source += "constexpr uint32_t probeWords = WaveCodec::rawFrames * 8U;\n"
    source += function(combine, "FrameMask") + function(combine, "ShortMask")
    # Use the previous pass for warp-wide results. The longest dependence
    # is the frame ballot followed by three index shuffles.
    source += r"""
namespace window {
uint32_t pass, op, ballot[2][12], xfer[2][12][32];
uint32_t asc_ballot(bool condition) {
    const uint32_t i = threadIdx.x & 31U, n = op++;
    if (!i) ballot[pass][n] = 0;
    if (condition) ballot[pass][n] |= 1U << i;
    return ballot[pass ^ 1][n];
}
uint32_t asc_shfl(uint32_t x, int lane, int) {
    xfer[pass][op][threadIdx.x & 31U] = x;
    return xfer[pass ^ 1][op++][lane];
}
unsigned __popc(unsigned x) { return __builtin_popcount(x); }
"""
    source += function(combine, "DecodeWindow")
    source += r"""
void check(unsigned epoch) {
    // Each Gather pair sees one packed half and one raw half. The
    // old window misses either a frame or a producer, the other is ready.
    for (unsigned first=0;first<8;first+=2) for(unsigned n=12;n<=15;++n)
    for (unsigned late=0;late<3;++late) {
        uint32_t page[2][768]{}, routes[80]{}, slots[64]{}, offsets[8]{};
        for (unsigned r=first;r<first+2;++r) {
            routes[r*10+8]=(1U<<16)|(1U<<24);
            routes[r*10+9]=1;
        }
        for (unsigned idx=0;idx<2;++idx) {
            auto* words=page[idx];
            uint32_t frames[2*17*8]{};
            words[8]=epoch; words[9]=~epoch;
            for (unsigned j=0;j<2;++j) for(unsigned f=0;f<(j?17:n);++f) {
                auto* tail=frames+(17*j+f)*8;
                tail[6]=epoch; tail[7]=~epoch^(j?17:n);
            }
            if(!idx) {
                if (late<2) frames[8*(late?33:n-1)+6]=epoch-1;
                else words[8]=epoch-1;
            }
            for (unsigned warp=0;warp<2;++warp) for(unsigned step=0;step<6;++step) {
                pass=step&1;
                for(unsigned lane=0;lane<32;++lane) {
                    threadIdx.x=warp*32+lane;
                    op=0;
                    DecodeWindow(words, routes, slots, offsets, first, first+2, 2, 0, epoch, frames);
                }
            }
        }
        const unsigned wanted=3U<<first;
        auto ready=[&](const uint32_t* w) {
            return wanted & (w[708]|(w[709]<<4)) & ~(w[706]>>8);
        };
        assert(ready(page[0])==((late==2?0U:late?1U:2U)<<first));
        assert(ready(page[1])==wanted);
        assert(page[1][707]==(n<<(4*first)));
    }
}
}
int main() {
    constexpr uint32_t generation = 0x32cc1122;
    window::check(generation);
    std::mt19937 rng(4321);
    for (uint32_t rank = 0; rank < 32; ++rank) {
        std::set<uint64_t> addresses;
        for (unsigned e = 0; e < 20; ++e) for (unsigned src = 0; src < 32; ++src) {
            auto a = CountFrame(640, 32, 28, rank, src, e, true);
            auto b = CountFrame(640, 32, 28, rank, src & 16U, e, true);
            assert(a.recordOffset == b.recordOffset + (src % 16)*20*512);
            assert(addresses.insert(a.recordOffset).second);
        }
        for (unsigned scenario = 0; scenario < 10; ++scenario) {
            uint32_t counts[640]{}, relative[640], ends[6]{}, tickets[5][8]{};
            for (unsigned i = 0; i < 640; ++i) {
                if (scenario < 5) counts[i] = (i == 128*scenario+127 ? 512 : 0);
                if (scenario == 6) counts[i] = (i%20 == 0 ? 0 : rng()%15);
                if (scenario == 7) counts[i] = i >= 384 ? 512 : 0;
                if (scenario == 8) counts[i] = i%128==0 || i%128==127;
                if (scenario == 9) counts[i] = i==383 ? 7 : (i==513 ? 2 : 0);
                relative[i] = counts[i];
            }
            for (unsigned g=0; g<5; ++g) {
                int64_t totals[4]{};
                auto* ticket = tickets[g];
                for (threadIdx.x=0; threadIdx.x<32; ++threadIdx.x) {
                    seq=0;
                    ScanFourExperts(relative+128*g, totals, ticket, generation, true);
                }
                assert(ticket[0]==generation && ticket[1]==~generation);
                unsigned n=0;
                for (unsigned j=0; j<128; ++j) {
                    for (unsigned k=0; k<counts[g*128+j] && n+k<5; ++k)
                        assert(ticket[3+n+k] == (j | (k<<7)));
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
                const unsigned first=std::upper_bound(ends+1,ends+6,r)-(ends+1);
                if (n==1 && r-ends[first]<5) {
                    unsigned entry=tickets[first][3+r-ends[first]], record=entry & 127U;
                    unsigned slot=((record+rank)&31U)*20+first*4+record/32;
                    assert(slot*512+(entry>>7)==slots[0]);
                }
                for (unsigned i=0; i<n; ++i) {
                    unsigned row=r+i*28, e=std::upper_bound(prefix,prefix+640,row)-prefix;
                    assert(slots[i]==(((rank+e)&31U)*20+e/32)*512 + row-(e?prefix[e-1]:0));
                    assert(todo[i]==i);
                }
            }
        }
    }

    static_assert(L::soloTx + 16ULL * L::rows * L::txStride == L::relayFrames);
    static_assert(L::RelayFrame(511)+L::frameStride == L::shortHalf);
    static_assert(L::end <= kEpServerDedupWindowUsableBytes);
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
    // The URMA directory must keep remote helper rows consumable before SO.
    // Exercise one and two warps, shared directory words and mixed raw rows.
    for (unsigned g = 3; g < 32; ++g) for (unsigned rows : {1U, 2U})
    for (unsigned first : {0U, 31U, 510U}) for (unsigned a = 12; a <= 16; ++a)
    for (unsigned b = 12; b <= 16; ++b) {
        uint32_t data[2][2048], ref[2][2048], sizes[16]{}, flags[48]{}, expected[48]{};
        uint32_t lengths = 0;
        const unsigned frames[] = {a, b};
        for (unsigned slot = 0; slot < 2; ++slot) {
            for (unsigned i = 0; i < 2048; ++i) data[slot][i] = ref[slot][i] = i ^ (slot << 17);
            const unsigned n = frames[slot], key = first + slot;
            sizes[slot * 8] = n * 504U - WaveCodec::body;
            if (slot >= rows || n == 16) continue;
            lengths |= n << (slot * 8);
            for (unsigned plane = 0; plane < 3; ++plane)
                if (!plane || ((n-12) & plane))
                    expected[plane * 16 + key / 32] |= 1U << (key % 32);
        }
        for (unsigned t = 32 * rows; t-- > 0;) {
            threadIdx.x = t;
            DescribeBatch(data[0], data[1], sizes, flags, first | ((first + 1) << 9),
                          rows, generation, OrderedDense(g));
        }
        assert(sizes[1] == lengths && std::equal(flags, flags + 48, expected));
        for (unsigned slot = 0; slot < 2; ++slot) {
            auto* row = data[slot];
            const unsigned n = frames[slot];
            if (slot >= rows || n == 16 || (Assisted(g) && !RemoteFrames(g))) {
                assert(std::equal(ref[slot], ref[slot] + 2048, row));
                continue;
            }
            for (unsigned i = 0; i < n; ++i) {
                assert(row[i*128 + 126] == generation);
                assert(row[i*128 + 127] == (~generation ^ n));
            }
            for (threadIdx.x = 0; threadIdx.x < 32; ++threadIdx.x)
                UnstampFrames(row, row + (n-1)*128, n);
            assert(std::equal(ref[slot], ref[slot] + n*126, row));
        }
    }
    // Simulate the exact two DMA ranges in FetchFrames. An unframed
    // neighbor may be self-owned or released by an ordered notification.
    for (unsigned a=0;a<=17;++a) for (unsigned b=0;b<=17;++b) {
        const unsigned sizes[]={a,b};
        WaveCodec::Row::payload=8192U;
        uint32_t input[4096], saved[4096], tails[80]{};
        for (auto &x:saved) x=rng();
        std::copy_n(saved,4096,input);
        for (int slot=0;slot<2;++slot) if (sizes[slot]) {
            const auto n=sizes[slot];
            uint32_t data[2176]{};
            auto* row=input+slot*2048;
            std::copy_n(row,2048,data);
            for (threadIdx.x=0;threadIdx.x<32;++threadIdx.x)
                StampFrames(data,n,generation);
            std::copy_n(data,std::min(2048U,n*128),row);
            if (n==17) std::copy_n(data+2048+88,40,tails+40*slot);
        }
        for (threadIdx.x=0;threadIdx.x<64;++threadIdx.x)
            RestorePair(input,tails,a,b);
        for (int slot=0;slot<2;++slot) {
            auto* row=input+2048*slot;
            auto count=sizes[slot] ? std::min(2048U,sizes[slot]*126) : 2048U;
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
    // Mix raw and compressed rows in one snapshot. Check all missing
    // positions including the half, stale padding and malformed counts.
    for (unsigned r=0;r<9;++r) for(unsigned missing=0;missing<=17;++missing)
    for(unsigned n: {0U,1U,11U,12U,13U,14U,15U,16U,17U,18U,255U}) {
        uint32_t probes[9*probeWords+80]{}, formats[8]{};
        for(unsigned k=0;k<9;++k) {
            const unsigned f=k==r ? n : 12U+k%4;
            auto* block=probes+k*probeWords;
            for(unsigned i=0;i<17;++i) {
                block[8*i+6]=generation-(i>=f || (i==missing && k==r));
                block[8*i+7]=~generation^f;
            }
        }
        for(threadIdx.x=32;threadIdx.x--;) {seq=0;ShortMask(probes,formats,511U,0U,generation);}
        const auto ready=probes[9*probeWords+64U];
        const bool arrived=((n>=12 && n<=15) || n==17) && missing>=n;
        assert(ready==(arrived ? 511U : 511U^(1U<<r)));
        for(unsigned k=0;k<9;++k) if(ready&(1U<<k)) {
            auto bits=k==8 ? probes[9*probeWords+65U] : formats[k];
            assert(bits==(k==r ? n : 12U+k%4));
        }
    }
    // Every fragment is independently visible. Unsent padding from the
    // preceding long packet must not be required after a shorter replay.
    for(unsigned n: {12U,13U,14U,15U,17U}) for(unsigned missing=0;missing<=17;++missing) {
        uint32_t flags[17*8]{};
        for(unsigned i=0;i<17;++i) {
            flags[8*i+6]=generation-(missing==i || i>=n);
            flags[8*i+7]=~generation^n;
        }
        for(threadIdx.x=32;threadIdx.x--;) {seq=0;FrameMask(flags,generation);}
        assert(flags[0]==(missing<n?0:n));
    }

}
"""
    path = tmp_path / "short.cpp"
    path.write_text(source)
    exe = tmp_path / "short"
    subprocess.run([cxx, "-std=c++17", "-O2", "-I", str(root / "deep_ep/include"),
                    str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_stream_gather(tmp_path):
    """Drive the device scheduler with two independent delayed completion queues."""
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    kernel = (root / "csrc/ubx/kernels/combine_ep32.h").read_text()
    start = kernel.index("    struct Pending {")
    pending = kernel[start:kernel.index("\n    };", start) + 7]
    start = kernel.index("    __aicore__ inline void StreamGather(")
    schedule = kernel[start:kernel.index("\n    }", start) + 6]
    model = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <cassert>
#include <random>
namespace wire = deep_ep::ep32_roce;
namespace trace { constexpr unsigned prefix_used = 1, incremental = 2; }
struct Harness {
    static constexpr bool Profile = false;
    static constexpr unsigned halfRoutesUb = 1, hostRoutesUb = 0;
    Harness* p_ = this;
    void Add(unsigned, uint64_t) {}
    bool queuedWindow_ = false;
    struct {unsigned count = 64;} lane_;
    std::mt19937_64 rng{51};
    unsigned calls = 0, role_ = 0, first_ = 0;
    uint64_t sent[2]{};
    unsigned mode = 0;
"""
    model += pending + r"""
    struct RouteSet {
        Pending work{};
        unsigned first = 0;
        bool second = false, live = false;
    };
    void QueueWindow(RouteSet& set, unsigned) {
        assert(!set.live && ++calls < 10000);
        if (!set.work.todo) return;
        set.first = set.work.Next();
        set.second = !set.second;
        set.live = true;
    }
    unsigned TakeWindow(RouteSet& set, unsigned role) {
        assert(set.live);
        set.live = false;
        unsigned pending = set.work.Rows(set.first);
        assert(pending);
        if (mode == 0) return 0;
        if (mode == role) return pending;
        return pending & rng();
    }
    void SelectSet(RouteSet& set, unsigned offset) {
        assert(!set.live);
        first_ = set.first;
        role_ = offset + 2;
    }
    void StartWave(unsigned first, unsigned, unsigned role, bool, bool) {
        assert(queuedWindow_ && role == role_ && first == first_);
    }
    unsigned ProbePending(Pending& work, unsigned, unsigned first, unsigned mask, bool) {
        assert(mask);
        if (rng() & 1) { work.Miss(first); return UINT32_MAX; }
        return first + __builtin_ctz(mask);
    }
    void consume(unsigned role, unsigned j) {
        assert(role == role_ && j / 8 == first_ / 8 && j < 64);
        auto& mask = sent[role - 2];
        assert(!(mask & (1ULL << j)));
        mask |= 1ULL << j;
    }
    void SendFramed(unsigned role, unsigned j, unsigned) { consume(role, j); }
    void ReturnReady(unsigned j) { consume(2, j); }
"""
    model += schedule + r"""
    void check(unsigned a, unsigned b) {
        sent[0] = sent[1] = calls = 0;
        RouteSet host, relay;
        auto rows = [&](unsigned n) {
            uint64_t valid = n == 64 ? ~0ULL : (1ULL << n) - 1;
            return wire::ReturnRows(n, rng() % 4) & valid & rng();
        };
        auto x = host.work.todo = rows(a);
        auto y = relay.work.todo = rows(b);
        StreamGather(host, relay);
        assert(!host.live && !relay.live && sent[0] == x && sent[1] == y);
    }
};
int main() {
    Harness m;
    for (; m.mode < 4; ++m.mode)
        for (unsigned n = 0; n <= 64; ++n)
            for (unsigned other = 0; other <= 64; ++other)
                m.check(n, other);
}
"""
    src = tmp_path / "stream.cpp"
    src.write_text(model.replace("__aicore__", ""))
    exe = tmp_path / "stream"
    subprocess.run([cxx, "-std=c++17", "-O2", "-I", str(root / "deep_ep/include"),
                    str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_framed_tail_reuse():
    """No previous packet can supply even a padding byte, including on raw fallback."""
    pitch = 10368
    for hidden in range(1024, 4097, 256):
        body = hidden + 100 * (hidden // 256) + 8
        raw = 2 * hidden
        full = (raw + 503) // 504
        dirty = b"X" * pitch
        current = b"Y" * pitch
        assert 5 * pitch + raw <= 60416
        for literals in range(hidden + 1):
            end = body + literals
            frames = (((end + 503) >> 3) * 8323) >> 19
            fallback = end > (full - 1) * 504
            assert fallback == (frames >= full)
            row = bytearray(dirty)
            row[:end] = current[:end]
            row[end:end + 512] = bytes(512)
            if fallback:
                frames = full
                row[:raw] = current[:raw]
            # The next step moves the embedded tag positions into the
            # remaining 8 bytes per frame, tested by test_framed_exchange.
            assert end + 512 + 32 <= pitch
            assert b"X" not in row[:frames * 504]
            assert row[end + 512:] == dirty[end + 512:]


def test_framed_exchange():
    """Each 504-byte payload keeps eight bytes free per frame, including raw rows."""
    from struct import pack, unpack_from

    for size in range(1, 8192 * 8 - 503):
        assert ((((size + 503) >> 3) * 8323) >> 19) == (size + 503) // 504
    for hidden in range(1024, 4097, 256):
        first = (hidden + 100 * (hidden // 256) + 8 + 503) // 504
        full = (2 * hidden + 503) // 504
        for encoded in (0, *range(first, full + 1)):
            n = encoded or full
            size = 2 * hidden if n == full else n * 504
            source = bytes((x * 37 + x // 256) & 255 for x in range(size))
            for epoch in (1, 0x81000002, 0xffffffff):
                wire = bytearray(n * 512)
                wire[:size] = source
                words = [i * 512 + 504 for i in range(n)]
                trailer = n * 504
                for i, dest in enumerate(words):
                    if i + 1 < n:
                        wire[trailer + i * 8:trailer + i * 8 + 8] = wire[dest:dest + 8]
                    wire[dest:dest + 8] = pack("<II", epoch, (epoch ^ 0xffffffff) ^ (encoded if not i else 0))
                flags = [unpack_from("<II", wire, offset) for offset in words]

                def complete(tags):
                    count = (tags[0][1] ^ epoch ^ 0xffffffff) or full
                    return (tags[0][0] == epoch and first <= count <= full and
                            all(tag == (epoch, epoch ^ 0xffffffff) for tag in tags[1:count]))

                assert complete(flags)
                for i in range(n):
                    late = flags.copy()
                    late[i] = (epoch - 1, late[i][1])
                    assert not complete(late)
                for i, dest in enumerate(words[:-1]):
                    wire[dest:dest + 8] = wire[trailer + i * 8:trailer + i * 8 + 8]
                assert wire[:size] == source


def test_reference_schedules(tmp_path):
    """Execute the actual task and DMA address arithmetic with host-side memory."""
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    source = (root / "csrc/ubx/kernels/combine_ep32.h").read_text()

    def method(name):
        start = source.index("__aicore__ inline void " + name + "(")
        return source[start:source.index("\n    }", start) + 6].replace("__aicore__", "")

    model = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <algorithm>
#include <cassert>
#include <cstring>
namespace wire = deep_ep::ep32_roce;
struct Record {
    unsigned id;
    template<class T> Record ReinterpretCast() { return *this; }
};
struct UbxTransport { static unsigned Tensor(unsigned a) {return a;} };
struct DataCopyExtParams {unsigned blocks, bytes, gap, padding, r;};
template<class T> struct DataCopyPadExtParams {bool pad; unsigned a,b,c;};
enum class HardEvent { MTE2_S,S_MTE2,V_MTE2,MTE3_V };
template<HardEvent> void Fence(){}
template<HardEvent> void WaitFlag(unsigned){}
namespace prof { enum tag {role,route_arrive,partial_begin,partial_end,source_begin,output_done,
                             member_ready_first,member_ready_last}; }
struct Stats { void Mark(prof::tag){} void Set(prof::tag,unsigned){} };
struct Schedule {
    unsigned core, lengths_[4], visits[4][512], offsets[64], capacity_=512, folds_=0;
    unsigned loads[56][4];
    unsigned readLive_=0, outputLive_=0, outputTurn_=0, scatter, team;
    static constexpr unsigned listMax=32;
    unsigned GetBlockIdx(){return core;}
    Stats stats, *p_=&stats;
    template<bool Raw> void WireScatter(unsigned, unsigned i, unsigned n){
        assert(i==scatter++ && n==team);
    }
    Record PlanRow(unsigned role, unsigned i){
        assert(i<32);
        return {(role&1)*32+i};
    }
    void DataCopyPad(Record dst, unsigned src, DataCopyExtParams p, DataCopyPadExtParams<uint8_t>){
        assert(p.bytes==40 && !(p.padding&1));
        for(unsigned i=0;i<p.blocks;++i){
            assert(dst.id<64);
            offsets[dst.id]=src;
            src+=p.bytes+p.gap;
            dst.id+=1+p.padding/2;
        }
    }
    void Admit(unsigned role, unsigned t, unsigned j, unsigned& count){
        assert(t<lengths_[role] && count<32 && j<32);
        assert(offsets[PlanRow(role,j).id]==wire::FoldRow(capacity_,role,lengths_[role],t));
        assert(!visits[role][t]++);
        ++loads[core][role];
        if(role==2) assert(core==t%32 && j<16);
        ++count;
    }
    void ProgressWire(unsigned){}
"""
    model += method("QueuePlan")
    schedule = method("PairSchedule")
    # Only the two device-specific tensor aliases need to be removed.
    model += "\n".join(line for line in schedule.splitlines()
                       if "scratch_ =" not in line and "status_ =" not in line)
    model += r"""
    void check(unsigned a,unsigned b,unsigned c,unsigned d,unsigned rows=0) {
        lengths_[0]=a; lengths_[1]=b; lengths_[2]=c; lengths_[3]=d;
        std::memset(visits,0,sizeof visits);
        std::memset(loads,0,sizeof loads);
        team=56-std::min(32u,std::max(c,d));
        scatter=0;
        for(core=0;core<56;++core) {
            std::memset(offsets,0xff,sizeof offsets);
            PairSchedule(rows);
            if(rows+a+b+d<=team){
                unsigned active=0;
                for (unsigned r=0;r<4;++r) active+=loads[core][r];
                assert(active<=1);
                if(core>=56-team && core<56-team+rows) assert(!active);
            }
            if(b>56) assert(loads[core][1]>=b/56 && loads[core][1]<=(b+55)/56);
        }
        assert(scatter==team);
        for(unsigned r=0;r<4;++r)
            for(unsigned t=0;t<lengths_[r];++t) assert(visits[r][t]==1);
    }
};
int main(){
    Schedule s;
    for(unsigned n=0;n<=512;++n){
        s.check(n,n,n,n);
        s.check(n,n,n,n,8*n);
        if(n<=56) for(unsigned r=0;r<=56;++r) s.check(n,n/2,n/3,n/4,r);
        for(unsigned m=0;m<=32;++m) s.check(512-n,n,m,m/2);
        s.check(1,512,n,512-n);
    }
}
"""
    src = tmp_path / "pairs.cpp"
    src.write_text(model)
    exe = tmp_path / "pairs"
    subprocess.run([cxx, "-std=c++17", "-O2", "-I", str(root / "deep_ep/include"),
                    str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_scatter_token_waves(tmp_path):
    """Check the kernel masks against the source token, including partial warps."""
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    source = (Path(__file__).resolve().parents[2] / "csrc/ubx/kernels/combine_ep32.h").read_text()
    start = source.index("inline void ScatterJobs(")
    scatter = source[start:source.index("\n}", start) + 2]
    model = r"""
#include <cassert>
#include <cstdint>
#define __ubuf__
struct { unsigned x; } threadIdx;
uint32_t words[4], invocation;
bool gather;
uint32_t asc_ballot(bool predicate) {
    assert(invocation < 4);
    if (gather && predicate) words[invocation] |= 1u << (threadIdx.x % 32);
    return words[invocation++];
}
template <bool RelayFirst>
""" + scatter + r"""
int main() {
    int32_t triples[256*3];
    uint32_t jobs[256+72];
    for (unsigned n=0; n<=64; ++n) for (unsigned phase=0; phase<8; ++phase) {
        unsigned desc[4]={n, (64u<<8)|64u, (128u<<8)|31u, (159u<<8)|(64u-n)};
        for (unsigned i=0; i<256; ++i) {
            triples[3*i]=(i*3+n)%32;
            triples[3*i+1]=(i*31+n)%512;
            triples[3*i+2]=i%8;
        }
        for (unsigned mode=0;mode<3;++mode) {
            const unsigned strips=mode==2 ? 4 : 1;
            const unsigned rank=phase*4, bins=mode==0 ? 3 : strips==1 ? 2 : 9;
            for (auto& v:jobs) v=~0u;
            for (unsigned w=0; w<64*strips; w+=32) {
                for (auto& v:words) v=0;
                // First collect the predicate bits, then replay each lane with the full ballot.
                for (int pass=1; pass>=0; --pass) {
                    gather=pass;
                    for (threadIdx.x=w; threadIdx.x<w+32; ++threadIdx.x) {
                        invocation=0;
                        if (!mode) ScatterJobs<true>(triples,jobs,rank,phase,desc[0],desc[1],desc[2],desc[3],strips);
                        else ScatterJobs<false>(triples,jobs,rank,phase,desc[0],desc[1],desc[2],desc[3],strips);
                    }
                }
            }
            for (unsigned i=0; i<strips*64; ++i) {
                const unsigned d=desc[i/64], len=d&255u;
                unsigned expected=bins;
                if (i%64<len) {
                    const unsigned row=(d>>8)+(i%64+len*phase/8)%len;
                    assert(jobs[i]>>17==row);
                    const unsigned index=(i/64)*64 + row - (d>>8); // UB strips are padded to 64
                    const unsigned wave=!mode ? !((triples[3*index]^rank)&8) :
                                        strips==1 ? 0 : triples[3*index+1]/64;
                    expected=((triples[3*index]^rank)&16) ? wave : bins-1;
                }
                for (unsigned b=0; b<bins; ++b)
                    assert(((jobs[256+b*strips*2+i/32]>>(i%32))&1u)==(b==expected));
            }
        }
    }
}
"""
    src, exe = tmp_path / "scatter.cpp", tmp_path / "scatter"
    src.write_text(model)
    subprocess.run([cxx, "-std=c++17", "-O2", str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_short_receive_masks(tmp_path):
    """Replay both receive decisions with out-of-order and stale frames."""
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    root = Path(__file__).resolve().parents[2]
    c = (root / "csrc/ubx/kernels/combine_ep32.h").read_text()
    d = (root / "deep_ep/include/deep_ep/impls/ep/dispatch_ep32_urma.hpp").read_text()
    start = c.index("inline uint32_t WireReady(")
    wire = c[start:c.index("inline void ReadWire(", start)]
    start = d.index("inline void ReadyRows(")
    ballot = d[start:d.index("\n}", start) + 2]
    model = r"""
#include <cassert>
#include <cstdint>
#include <random>
#define __ubuf__
#define __aicore__
#define __popc __builtin_popcount
struct { unsigned x; } threadIdx;
uint32_t votes[2], pos;
uint32_t asc_ballot(bool predicate) {
    uint32_t v=votes[pos++];
    assert(predicate == bool((v>>threadIdx.x)&1U));
    return v;
}
""" + ballot + r"""
enum class HardEvent { V_S };
template<HardEvent> void WaitFlag(uint32_t) {}
namespace WaveCodec { constexpr unsigned firstFrame=12; }
constexpr unsigned rawFrames=17, probeBase=0, pagePitch=3000;
unsigned reads;
struct Words {
    uint64_t first[10]{};
    uint64_t GetValue(unsigned i) { assert(!(i%32) && i/32<10); ++reads; return first[i/32]; }
};
struct Bitmap {
    uint32_t seen[10]{};
    template<class T> Bitmap ReinterpretCast() { return *this; }
    uint32_t GetValue(unsigned i) { assert(i<10); return seen[i]; }
};
struct Probe {
    uint32_t epoch_;
    Words page;
    Bitmap bitmap;
    struct Storage {
        Bitmap *data;
        Bitmap operator[](unsigned i) { assert(i==2560); return *data; }
    } ub_{&bitmap};
    Words FlagPage(unsigned) { return page; }
""" + wire + r"""
};
int main() {
    std::mt19937 rng(62);
    for (uint32_t trial=0;trial<10000;++trial) {
        uint32_t n=1+rng()%16, original=n, total=0;
        alignas(32) float sums[128]={};
        while (n) {
            votes[0]=votes[1]=0;
            for (unsigned j=0;j<n;++j) {
                sums[8*j]=!(rng()%3)?0.f:(rng()%2?72.f:(rng()%2?-13.f:72.5f));
                if (sums[8*j]!=0.f) votes[0]|=1U<<j;
                if (sums[8*j]<0 || sums[8*j]>72.f) votes[1]|=1U<<j;
            }
            for(threadIdx.x=0;threadIdx.x<32;++threadIdx.x) {
                pos=0; ReadyRows(sums,n,9);
            }
            auto* out=reinterpret_cast<uint32_t*>(sums);
            assert(out[1]==votes[0] && out[2]==votes[1]);
            uint32_t got=out[1], last=n;
            assert((got >> n) == 0);
            for (unsigned i=0;i<unsigned(__popc(got));++i) {
                unsigned j=out[3+8*i];
                assert(j<last && (got&(1U<<j)) && sums[8*j]!=0);
                last=j;
            }
            total += __popc(got);
            n -= __popc(got);
        }
        assert(total==original);
        Probe p{};
        p.epoch_=rng()|1U;
        unsigned task=rng()%1023+1, wanted=0, idx=0, length[10]{}, headerReads=0;
        bool stalled=false;
        for(unsigned bit=0;bit<10;++bit) if(task&(1U<<bit)) {
            unsigned code=rng()%2 ? 0U : 12U + rng()%6;
            unsigned len=length[bit]=code?code:17U;
            unsigned stale=rng()%3?len:rng()%len;
            uint32_t seen=(1U<<len)-1U;
            if(code) seen &= ~1U;
            if(stale<len) seen &= ~(1U<<stale);
            p.page.first[idx]=(uint64_t(~p.epoch_^code)<<32)|(p.epoch_-unsigned(!stale));
            p.bitmap.seen[idx++]=seen;
            if (!stalled && !(seen&1U)) ++headerReads;
            if(stale<len) stalled=true;
            if(!stalled) wanted|=1U<<bit;
        }
        unsigned lo=0,hi=0;
        reads=0;
        assert(p.WireReady(task<<11,0,lo,hi)==wanted && reads==headerReads);
        for(unsigned bit=0;bit<10;++bit) if(wanted&(1U<<bit))
            assert(p.WireSize(bit,lo,hi)==length[bit]);
    }
}
"""
    src, exe = tmp_path / "probe.cpp", tmp_path / "probe"
    src.write_text(model)
    subprocess.run([cxx, "-std=c++17", "-O2", "-fno-strict-aliasing", "-fsanitize=undefined",
                    "-fno-sanitize-recover=undefined", str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_paired_receiver_observations(monkeypatch):
    import runpy
    report = runpy.run_path(str(Path(__file__).with_name("report_ep32_r20.py")))["combine_tails"]
    def tail(rank, step, bs, arrival):
        return dict(bs=bs, rank=rank, iteration=step, last_return_us=7,
                    last_observed_us=arrival, output_done_us=arrival + 1)
    rows = [tail(0, 5, 32, 10), tail(16, 6, 32, 11), tail(16, 5, 1, 12), tail(16, 5, 32, 13)]
    monkeypatch.setitem(report.__globals__, "local_combine_tails", lambda path: iter(rows))
    a, b, c, d = report(None)
    assert a["paired_last_observed_us"] == 13 and d["paired_output_done_us"] == 11
    assert b["paired_last_observed_us"] == c["paired_output_done_us"] == ""


def test_folded_suffix_pipeline(tmp_path):
    """Replay the device scheduler with delayed K slots and track the two flag pages."""
    cxx = shutil.which("c++")
    if not cxx:
        pytest.skip("Requires C++17")
    source = (Path(__file__).resolve().parents[2] / "csrc/ubx/kernels/combine_ep32.h").read_text()
    start = source.index("void ProgressWire(uint32_t count)")
    body = source[start:source.index("\n    }", start) + 6]
    model = r"""
#include <cassert>
#include <cstdint>
#include <random>
enum class HardEvent { S_MTE2 };
template<HardEvent> void Fence() {}
namespace prof { enum {member_poll_ticks,final_poll_ticks}; }
struct Timer {
    uint64_t Clock() { return 0; }
    void Elapsed(int, uint64_t) {}
    void First(int) {}
    void Add(int,int=1) {}
};
namespace prof { enum {final_end1,final_end2,final_end3}; }
struct State {
    static constexpr bool Profile=false;
    static constexpr unsigned kept=9;
    uint32_t bs_=0, pendingReturn_=0, lengths_[4]{};
    Timer clock, *p_=&clock;
    uint32_t entries[32]{}, left[32]{}, page[2]{}, status[2]{}, probes[32]{}, early=0;
    struct List {
        uint32_t* e;
        uint32_t GetValue(unsigned i){ assert(i<32); return e[i]; }
        void SetValue(unsigned i,uint32_t t){ assert(i<32); e[i]=t; }
    };
    List Waiting(){return {entries};}
    void IssueReturn(){assert(false);}
    uint32_t ReadProbe(uint32_t task, unsigned i){
        assert(i<2 && !status[i] && left[task&511]==((task>>11)&1023));
        status[i]=1; page[i]=task;
        return __builtin_popcount(left[task&511])*32;
    }
    void MatchProbe(unsigned n,unsigned i){
        assert(status[i]==1 && n==32*__builtin_popcount((page[i]>>11)&1023));
        status[i]=2;
    }
    uint32_t WireReady(uint32_t task,unsigned i,uint32_t&,uint32_t&){
        assert(status[i]==2 && page[i]==task);
        status[i]=0;
        unsigned j=task&511, mask=left[j], n=++probes[j];
        assert(n<=12 && mask);
        return n==1 ? 0U : mask & ((1U<<n)-1U);
    }
    void ConsumeTask(uint32_t task,uint32_t take,uint32_t,uint32_t,uint32_t index,bool prefetch){
        unsigned j=task&511;
        assert(take && (left[j]&take)==take && index<kept);
        left[j]^=take;
        if(prefetch){
            assert(left[j] && lengths_[(task>>9)&3]<=32);
            ++early;
            ReadProbe(task^(take<<11),0);
        }
    }
""" + body + r"""
};
int main(){
    std::mt19937 rng(64);
    for(unsigned n=0;n<=32;++n) for(unsigned trial=0;trial<128;++trial){
        State s;
        for(auto& b:s.lengths_) b=trial%2?512:32;
        for(unsigned j=0;j<n;++j){
            s.left[j]=trial<2?1023:1+rng()%1023;
            s.entries[j]=j|((rng()%4)<<9)|(s.left[j]<<11)|(j<<21)|(j<<26);
        }
        s.ProgressWire(n);
        assert(!s.status[0] && !s.status[1]);
        for(auto mask:s.left) assert(!mask);
        if(trial%2) assert(!s.early);
        if(!trial && n==1) assert(s.early);
    }
}
"""
    src = tmp_path / "suffix.cpp"
    exe = tmp_path / "suffix"
    src.write_text(model)
    subprocess.run([cxx, "-std=c++17", "-O2", str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
