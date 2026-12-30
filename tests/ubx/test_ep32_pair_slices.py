"""Host replay of the zq8-style contiguous copy ranges and physical slot mapper."""

from pathlib import Path
import shutil
import subprocess

import pytest


def test_contiguous_copy_ranges(tmp_path):
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    repo = Path(__file__).resolve().parents[2]
    src = (repo / "deep_ep/include/deep_ep/impls/ep/dispatch.hpp").read_text()
    start = src.index("inline void MapExpertSlice(")
    mapper = src[start:src.index("\n}", start) + 2]
    program = r"""
#include <deep_ep/layout/ep/ep32_roce_protocol.hpp>
#include <array>
#include <cassert>
#include <vector>
#include <cstdint>
using namespace deep_ep::ep32_roce;
#define __ubuf__
struct {unsigned x;} threadIdx;
""" + mapper + r"""
int main() {
    for (unsigned mode = 0; mode < 6; ++mode) for (unsigned rank : {0U,15U,16U,31U}) {
        int32_t prefix[640];
        std::vector<unsigned> expected;
        for (unsigned r = 0; r < 640; ++r) {
            const unsigned n = mode == 0 ? 0U : mode == 1 ? (r == 639 ? 1U : 0U) :
                mode == 2 ? (r < 12 ? 512U : 0U) : mode == 3 ? ((r % 160) == 0 ? 512U : 0U) :
                mode == 4 ? (r%3 ? 0U : 17U) : (r * 7 + rank) % 13U;
            for (unsigned j = 0; j < n; ++j)
                expected.push_back((((r % 32 + rank) % 32) * 20 + r / 32) * 512 + j);
            prefix[r] = int32_t(expected.size());
        }
        unsigned cursor = 0;
        for (unsigned core = 0; core < 56; ++core) {
            auto s = Producer(640,core,56);
            const unsigned prev = s.begin ? s.begin-1 : 0;
            assert((s.end-1)/160 - prev/160 <= 1);
            const unsigned n = prefix[s.end-1] - cursor;
            assert(n <= 12*512);
            std::vector<unsigned> slots(n,~0U), pending(n,~0U);
            for (threadIdx.x=0;threadIdx.x<256;++threadIdx.x)
                MapExpertSlice(prefix+prev,slots.data(),pending.data(),s.begin,s.end-s.begin,cursor,n,rank);
            for(unsigned i=0;i<n;++i) assert(slots[i]==expected[cursor+i] && pending[i]==i);
            cursor+=n;
        }
        assert(cursor==expected.size());
    }
    for (unsigned bs=1;bs<=512;++bs) {
        std::array<unsigned,512> produced{},sent{},copied{};
        for (unsigned worker=0;worker<55;++worker) {
            auto span=Producer(bs,worker,55);
            for (unsigned i=span.begin;i<span.end;++i) ++produced.at(i);
        }
        for (unsigned writer=0;writer<2;++writer) for(unsigned qp=writer;qp<8;qp+=2) {
            auto span=Producer(bs,qp,8);
            assert(span.end-span.begin<=64);
            for (unsigned i=span.begin;i<span.end;++i) ++sent.at(i);
        }
        for (unsigned core=0;core<32;++core) for(unsigned i=core;i<bs;i+=32) ++copied.at(i);
        for (unsigned t=0;t<bs;++t) assert(produced[t]==1 && sent[t]==1 && copied[t]==1);
    }
}
"""
    path = tmp_path / "slices.cpp"
    path.write_text(program)
    exe = tmp_path / "slices"
    subprocess.run([compiler, "-std=c++17", "-O2", "-I", str(repo / "deep_ep/include"),
                    str(path), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
