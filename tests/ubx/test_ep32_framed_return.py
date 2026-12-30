"""Replay the actual short return stamp, generation test and lossless restore on CPU."""

from pathlib import Path
import shutil
import subprocess

import pytest


def test_framed_return(tmp_path):
    compiler = shutil.which("c++")
    if not compiler:
        pytest.skip("Requires C++17")
    source = (Path(__file__).parents[2] / "csrc/ubx/kernels/combine_ep32.h").read_text()
    kernels = []
    for name in ("StampFrames", "CheckReturnFrames", "UnstampFrames"):
        start = source.index("inline void " + name + "(")
        kernels.append(source[start:source.index("\n}", start) + 2])
    code = r"""
#include <cassert>
#include <cstdint>
#include <random>
#include <array>
#define __ubuf__
namespace WaveCodec {
constexpr uint32_t rawFrames = 17;
struct Row { static constexpr uint32_t payload = 8192; };
}
struct {unsigned x;} threadIdx;
unsigned ballot;
unsigned asc_ballot(bool b) {
    return ballot |= unsigned(b) << (threadIdx.x & 31);
}
""" + "\n".join(kernels) + r"""
int main() {
    constexpr uint32_t epoch = 123;
    std::mt19937 g(42);
    std::array<unsigned, 32*17*8> bytes{};
    std::array<unsigned, 544+8> flags{};
    for(unsigned rows=1; rows<=4; ++rows) for(unsigned n : {12,13,14,15,17}) {
        for(auto& x:bytes) x = g();
        const auto pristine = bytes;
        for(unsigned i=0;i<32;++i) {
            threadIdx.x=i;
            StampFrames(bytes.data(),n,epoch);
        }
        for(int miss=-1; miss<int(n); ++miss) {
            for(unsigned r=0;r<rows;++r) for(unsigned i=0;i<17;++i) {
                flags[(r*17+i)*8+6]=bytes[i*128+126] - unsigned(miss==int(i) && r+1==rows);
                flags[(r*17+i)*8+7]=bytes[i*128+127];
            }
            for(unsigned r=0;r<rows;++r) {
                ballot=0;
                // Descending lanes make ballot complete for the writing lane.
                for(int i=31;i>=0;--i) {
                    threadIdx.x=32*r+i;
                    CheckReturnFrames(flags.data(),rows,epoch);
                }
                assert(flags[544+r]==((miss>=0 && r+1==rows) ? 0U : n==17 ? 1U : n));
            }
        }
        for(unsigned i=0;i<32;++i) {
            threadIdx.x=i;
            UnstampFrames(bytes.data(), bytes.data()+(n-1)*128, n);
        }
        for(unsigned i=0; i<(n==17 ? 2048U : n*126); ++i) assert(bytes[i]==pristine[i]);
    }
}
"""
    path = tmp_path / "return.cpp"
    path.write_text(code)
    exe = tmp_path / "return"
    subprocess.run([compiler, "-std=c++17", "-O2", str(path), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
