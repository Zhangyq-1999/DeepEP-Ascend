# Copyright (c) 2026, Lu Lu
# Modified by ryan_li 2026

"""CPU checks for the LL device ST launcher, reference and measurement contract."""

import csv
import importlib.util
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
from types import SimpleNamespace

import pytest

spec = importlib.util.spec_from_file_location("ll_st", Path(__file__).with_name("test_ep_low_latency.py"))
st = importlib.util.module_from_spec(spec)
spec.loader.exec_module(st)


def test_ep32_direct_return_lanes():
    # Independent construction by the long team's 28 producers. The odd
    # local tasks share the upper 128 bits with the second short team.
    routes = [[] for _ in range(32)]
    routes[16] = [[0, 321], [0, 2, 321]] * 128
    routes[17] = [[0, 321]] * 255
    routes[0] = [[0, 321]] * 512
    triples = [(16, 1, 0)] * 14337
    flags = [0] * (3 * 224)
    hits = [0, 28, 55, 56, 282, 56 * 31, 56 * 32, 7167, 7168, 7196, 14336]
    for row in hits:
        triples[row] = (16, 0, 0)
        j, owner = divmod(row, 28)
        idx = (j // 256 * 28 + owner) * 8 + 4 * (j & 1) + (j % 256) // 64
        flags[idx] |= 1 << (j // 2 % 32)
    triples[1:3] = [(17, 0, 0), (0, 0, 0)]
    st.verify_ep32_direct_returns(flags, triples, 0, routes, 640)
    flags[4] ^= 1
    with pytest.raises(AssertionError, match="row=28 .*actual=False expected=True"):
        st.verify_ep32_direct_returns(flags, triples, 0, routes, 640)
    flags[4] ^= 1
    flags[8] |= 1
    with pytest.raises(AssertionError, match="row=1 .*actual=True expected=False"):
        st.verify_ep32_direct_returns(flags, triples, 0, routes, 640)


def test_ep32_single_token_folds():
    # One token, one slot in each source group and one masked slot. The
    # fixture deliberately leaves unused lanes poisoned between launches.
    import struct

    words = [-1] * (32 + 4 * 8 * 640)
    ids = [0, 20, 160, 320, 480, 500, 520, -1]
    routes = [[ids] for _ in range(32)]
    for role in range(4):
        words[8 * role] = 2
        start = 32 + role * 8 * 640
        words[start:start+8] = struct.unpack("<8I", struct.pack("<8f", 1/32, 2/32, 3/32, 4/32, 5/32, 6/32, 7/32, 0))
        words[start+8] = sum(mask << (8 * (group ^ role)) for group, mask in enumerate([3, 4, 8, 112]))
        words[start+9] = 8 + (1 << 15) + (2 << 18)
    st.verify_ep32_folds(words, 512, 0, routes, 640)
    for offset in (0, 8, 16, 24, 32, 40, 41, 32 + 3 * 8 * 640 + 8):
        bad = words.copy()
        bad[offset] = 0
        with pytest.raises(AssertionError, match="EP32 fold"):
            st.verify_ep32_folds(bad, 512, 0, routes, 640)


def test_launch_identities():
    args = st.make_parser().parse_args(["--num-nodes", "2", "--node-rank", "1"])
    assert st.launch_config(args, {}) == (16, 8, None)
    assert st.launch_config(args, {"WORLD_SIZE": "4", "RANK": "2"}) == (32, 16, None)
    assert st.launch_config(args, {"WORLD_SIZE": "16", "RANK": "9", "LOCAL_RANK": "1"}) == (16, 9, 1)
    with pytest.raises(ValueError, match="torchrun"):
        st.launch_config(args, {"LOCAL_RANK": "0"})


@pytest.mark.parametrize(
    "world,argv",
    [
        (8, []),
        (16, ["--num-max-tokens-per-rank", "513"]),
        (16, ["--num-tokens", "513"]),
        (16, ["--num-tokens", "32", "--num-max-tokens-per-rank", "16"]),
        (16, ["--num-sms", "64"]),
        (16, ["--num-qps", "2"]),
        (16, ["--num-bytes", str(2 << 20)]),
        (16, ["--num-bytes", str(10 << 30)]),
    ],
)
def test_reject_ht_cases(world, argv):
    with pytest.raises(ValueError):
        st.validate_args(st.make_parser().parse_args(argv), world)


def test_ll_capacity_boundary_and_defaults():
    args = st.make_parser().parse_args(["--num-tokens", "8", "--num-max-tokens-per-rank", "255"])
    assert st.validate_args(args, 16) == 255
    assert not args.skip_check and not args.skip_perf_test and args.repeat_combine >= 2
    assert st.validate_args(st.make_parser().parse_args([]), 16) == 512
    for b in (257, 511, 512):
        args = st.make_parser().parse_args(["--num-tokens", str(b)])
        assert st.validate_args(args, 16) == 512


def test_ep16_layout_capacity_and_token_addresses(tmp_path):
    compiler = shutil.which("c++")
    if compiler is None:
        pytest.skip("C++ compiler unavailable")
    source = tmp_path / "ep16_storage.cpp"
    source.write_text(r"""
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <type_traits>
#include <utility>
#include <deep_ep/layout/ep/dispatch_ep16.hpp>

template <unsigned H, unsigned E, deep_ep::layout::InputMode Mode>
void check_capacity() {
    using L = deep_ep::layout::DispatchLayout<H, 512, E, 8, Mode>;
    static_assert(L::kCapacity == deep_ep::kEp16MaxTokens);
    constexpr auto recordCount = (L::kCapacity + deep_ep::kPlanTokens - 1) / deep_ep::kPlanTokens;
    static_assert(recordCount == 74 && recordCount * 512 == deep_ep::kPlanAreaBytes);
    static_assert(deep_ep::layout::kPair8PlanInbox + deep_ep::kPlanAreaBytes +
                  deep_ep::kEp16MaxPeerBiasBytes <= deep_ep::kEp16DispatchBankBytes);
    static_assert(L::kMaxTasks >= (L::kCapacity * L::kNumRanks + deep_ep::kReceiverCount - 1U) /
                                     deep_ep::kReceiverCount);
    static_assert(sizeof(typename L::DispatchUBLayout) <= 192U * 1024U);
    static_assert(deep_ep::kEp16DispatchBanks == 3U);
    static_assert(deep_ep::kEp16DispatchBankBytes == 256ULL << 20U);
    for (unsigned bank : {0U, 1U, 2U}) {
        const auto& mem = L::kBanks[bank];
        assert(mem.Fits(bank));
        assert(mem.recv == uint64_t(bank) * deep_ep::kEp16DispatchBankBytes + (2U << 20U));
        assert(mem.recv < mem.mirror);
        assert(mem.mirror < mem.count_recv && mem.count_recv < mem.count_relay);
        assert(mem.count_relay + 6U * 512U == deep_ep::layout::Ep16PlanInbox(bank, 0U));
        assert(mem.end == mem.count_relay + 6U * 512U + deep_ep::kPlanAreaBytes);
    }
}

template <unsigned H, unsigned M, unsigned E, unsigned K, deep_ep::layout::InputMode Mode>
void check() {
    using L = deep_ep::layout::DispatchLayout<H, M, E, K, Mode>;
    using UB = typename L::DispatchUBLayout;
    using Sender = typename L::SenderUB;
    using Receiver = typename L::ReceiverUBLayout;
    using Counts = decltype(std::declval<Receiver>().staging.counts);
    using TokenPoll = decltype(std::declval<Sender>().state.poll);
    static_assert(std::is_standard_layout_v<UB>);
    static_assert(sizeof(UB) == deep_ep::layout::WorkspaceBytes(H, M, E, K, Mode));
    static_assert(sizeof(UB) <= 192U * 1024U);
    static_assert(offsetof(UB, bitmap) >= sizeof(Sender));
    static_assert(offsetof(UB, bitmap) >= sizeof(Receiver));
    static_assert(offsetof(Sender, tokens) % 256U == 0U);
    static_assert(offsetof(Receiver, prefix) % 256U == 0U);
    static_assert(offsetof(Receiver, probe_results) % 256U == 0U);
    static_assert(offsetof(Receiver, row_meta) % 32U == 0U);
    static_assert(sizeof(TokenPoll) == 256U);
    static_assert(L::kBanks[0].mirror - L::kBanks[0].recv ==
                  uint64_t(16U) * deep_ep::kEp16MaxTokens * deep_ep::layout::kEp16MaxSlotBytes);
    static_assert(uint64_t(16U) * M * L::kTokenGmStride <= L::kBanks[0].mirror - L::kBanks[0].recv);
    static_assert(L::kBanks[1].end - L::kBanks[0].end == deep_ep::kEp16DispatchBankBytes);
    static_assert(sizeof(deep_ep::layout::CountFrame::counts) / sizeof(uint32_t) == 64U);
    static_assert(offsetof(deep_ep::layout::CountFrame, counts) == 0U);
    static_assert(offsetof(deep_ep::layout::CountFrame, card_tokens) == 320U);
    static_assert(offsetof(deep_ep::layout::CountFrame, num_tokens) == 324U);
    static_assert(offsetof(deep_ep::layout::CountFrame, card_bitmap) == 256U);
    static_assert(offsetof(deep_ep::layout::CountFrame, reserved) == 328U);
    static_assert((deep_ep::kEp16MaxTokens << deep_ep::kEp16CountTokenShift) !=
                  deep_ep::kEp16TokenSentinel);
    static_assert(deep_ep::kEp16MaxTokens * 8U <= deep_ep::kEp16CountValueMask);
    static_assert(sizeof(deep_ep::layout::CountFrame::card_bitmap) * 8U >= M);
    static_assert(M * K < L::Wire::kInvalidExpertOrdinal);
    static_assert(L::kMaxTasks == (M * L::kNumRanks + deep_ep::kReceiverCount - 1U) /
                                     deep_ep::kReceiverCount);
    static_assert(sizeof(Receiver::pending) / sizeof(uint32_t) >= L::kMaxTasks);
    static_assert(sizeof(L::SenderUBLayout::seen) / sizeof(uint32_t) >= E);
    static_assert(offsetof(Counts, frame) == L::kRouteWords * sizeof(uint32_t));
    static_assert(offsetof(Counts, plans) == offsetof(Counts, frame) + sizeof(deep_ep::layout::CountFrame));
    static_assert(sizeof(Counts::plans[0]) == 512U);
    static_assert(sizeof(Counts::plans) == L::kPlanPublishFrames * 512U);
    constexpr uint64_t scale_bytes = Mode == deep_ep::layout::InputMode::Fp8 ? ((H + 127U) / 128U) * 4U : 4U;
    constexpr uint64_t aligned_scales = deep_ep::math::align<uint64_t>(scale_bytes, 32U);
    constexpr uint64_t valid = H + aligned_scales + 64U;
    constexpr uint64_t tail = valid % 512U;
    constexpr uint64_t wire = valid - tail + (tail == 0U ? 0U : (tail <= 128U ? 128U : 512U));
    static_assert(L::kTokenValidBytes == valid && L::kTokenWireBytes == wire);
    static_assert(L::kTokenGmStride == deep_ep::math::align<uint64_t>(L::kTokenWireBytes, 512U));
    static_assert(L::kTokenUbStride == L::kTokenWireBytes);
    static_assert(sizeof(Receiver::row_meta[0][0]) == 32U);
    static_assert(sizeof(Counts) == deep_ep::math::align<uint64_t>(
                      L::kRouteWords * 4U + 512U + sizeof(Counts::plans), 256U));
    static_assert(L::kTokenSampleBytes == ((valid + 511U) / 512U) * 32U + aligned_scales + 64U);
    static_assert(L::Wire::kExpertIdPhysical == H + aligned_scales);
    static_assert(L::Wire::kExpertOrdinalPhysical == H + aligned_scales + 16U);
    static_assert(L::Wire::kGlobalIdPhysical == H + aligned_scales + 32U);
    static_assert(L::kTokenProbeCount == (valid + 511U) / 512U);

    UB storage;
    Receiver receiver_storage;
    auto* count_frame = reinterpret_cast<uint8_t*>(&receiver_storage.staging.counts.frame);
    auto* plan_frames = receiver_storage.staging.counts.plans[0];
    assert(plan_frames == count_frame + sizeof(deep_ep::layout::CountFrame));
    assert(uintptr_t(plan_frames) % 32U == 0U);
    assert(plan_frames + sizeof(Counts::plans) <=
           reinterpret_cast<uint8_t*>(&receiver_storage.staging) + sizeof(receiver_storage.staging));
    alignas(256) uint8_t sampled_storage[8][L::kSampleStride];
    deep_ep::layout::UbTokenBuffer<L> tokens(storage.workspace.sender.tokens[0], 1U, 8U);
    for (unsigned slot = 0; slot < 8; ++slot) {
        const auto token = tokens.get_token_buffer(slot);
        auto* base = storage.workspace.sender.tokens[slot];
        assert(token.get_num_bytes() == L::kTokenWireBytes);
        assert(token.get_base_ptr() == base);
        assert(token.get_hidden_ptr() == base);
        assert(uintptr_t(base) % 32U == 0U);
        assert(token.get_metadata_ptr() == base + H);
        assert(token.get_expert_ids_ptr() == base + L::Wire::kExpertIdPhysical);
        assert(token.get_expert_ordinals_ptr() == base + L::Wire::kExpertOrdinalPhysical);
        assert(token.get_sf_ptr() == base + H);
        assert(token.get_global_id_ptr() == base + L::Wire::kGlobalIdPhysical);
        deep_ep::layout::TokenLayout<true> sample(H, Mode, sampled_storage[slot]);
        auto* sampledBase = sampled_storage[slot];
        assert(sample.get_num_bytes() == L::kTokenSampleBytes);
        assert(sample.get_metadata_ptr() == sampledBase + L::kSampledMetadataOffset);
        assert(sample.get_expert_ordinals_ptr() == sampledBase + L::kSampledMetadataOffset + aligned_scales + 16U);
        auto* ordinals = token.template get_expert_ordinals_ptr<uint16_t>();
        auto* ids = token.template get_expert_ids_ptr<uint16_t>();
        const unsigned token_id = slot % M;
        *token.template get_global_id_ptr<uint32_t>() = 15U * M + token_id;
        for (unsigned k = 0U; k < 8U; ++k) {
            ordinals[k] = k < K ? uint16_t(M * K - 1U) : L::Wire::kInvalidExpertOrdinal;
            ids[k] = k < K ? 0U : 0xFFFFU;  // Repeated experts retain distinct ordinals.
        }
        std::memcpy(sample.get_metadata_ptr(), token.get_metadata_ptr(), L::kSampledMetadataBytes);
        auto* sampled_ordinals = sample.template get_expert_ordinals_ptr<uint16_t>();
        const auto global_id = *sample.template get_global_id_ptr<uint32_t>();
        assert(global_id / M == 15U && global_id % M == token_id);
        for (unsigned k = 0U; k < 8U; ++k) {
            assert(sampled_ordinals[k] == (k < K ? M * K - 1U : 0xFFFFU));
            assert(sample.template get_expert_ids_ptr<uint16_t>()[k] == (k < K ? 0U : 0xFFFFU));
        }
        assert(sample.get_sf_ptr() == sample.get_metadata_ptr());
        assert(sample.get_global_id_ptr() + 32U == sampledBase + L::kTokenSampleBytes);
        for (unsigned probe = 0; probe < L::kTokenProbeCount; ++probe) {
            const auto offset = L::get_token_probe_offset(probe);
            assert(offset % 512U == 0U);
            assert(offset + 32U <= L::kTokenValidBytes);
            if (probe) assert(offset > L::get_token_probe_offset(probe - 1U));
            assert(token.get_probe_ptr(probe) == base + offset);
            const auto sampled = probe * 32U;
            assert(sample.get_probe_ptr(probe) == sampledBase + sampled);
            assert(sampled == probe * 32U);
            assert(sampled + 32U <= L::kTokenSampleBytes);
        }
        for (unsigned offset = 0U; offset < L::kTokenWireBytes; offset += 512U) {
            bool covered = false;
            for (unsigned probe = 0U; probe < L::kTokenProbeCount; ++probe)
                covered |= L::get_token_probe_offset(probe) == offset;
            assert(covered);  // Metadata checks also include its physical 512 B probes.
        }
    }
    auto* peer = reinterpret_cast<uint8_t*>(uintptr_t(8ULL << 30U));
    for (unsigned bank : {0U, 1U, 2U}) {
        const auto& mem = L::kBanks[bank];
        const auto recv = mem.get_recv_buffer(peer);
        const auto mirror = mem.get_mirror_buffer(peer);
        assert(uintptr_t(recv.get_buffer_end_ptr()) <= uintptr_t(peer) + mem.mirror);
        assert(uintptr_t(recv.get_buffer_end_ptr()) ==
               uintptr_t(peer) + mem.recv + uint64_t(16U) * M * L::kTokenGmStride);
        assert(uintptr_t(mirror.get_buffer_end_ptr()) <= uintptr_t(peer) + mem.count_recv);
        for (unsigned q = 0U; q < M; ++q) {
            for (unsigned row : {0U, 15U}) {
                assert(uintptr_t(recv.get_token_buffer(row, q).get_base_ptr()) ==
                       uintptr_t(peer) + mem.recv + (uint64_t(row) * M + q) * L::kTokenGmStride);
                assert(uintptr_t(recv.get_token_buffer(row, q).get_base_ptr()) % 512U == 0U);
            }
        }
        assert(uintptr_t(mem.get_count_recv_ptr(peer, 15U)) ==
               uintptr_t(peer) + mem.count_recv + 15U * 512U);
        assert(uintptr_t(mem.get_count_relay_ptr(peer, 5U)) ==
               uintptr_t(peer) + mem.count_relay + 5U * 512U);
        assert(uintptr_t(mem.get_plan_ptr(peer, 73U)) ==
               uintptr_t(peer) + deep_ep::layout::Ep16PlanInbox(bank, 73U));
    }
}

template <unsigned H, unsigned M, unsigned E, unsigned K>
void modes() {
    check<H, M, E, K, deep_ep::layout::InputMode::Fp8>();
    check<H, M, E, K, deep_ep::layout::InputMode::SharedSmoothInt8>();
}
template <unsigned H, unsigned M, unsigned E, unsigned... Ks>
void all_topk(std::integer_sequence<unsigned, Ks...>) {
    (modes<H, M, E, Ks + 1U>(), ...);
}
int main() {
    check_capacity<4096, 640, deep_ep::layout::InputMode::SharedSmoothInt8>();
    check_capacity<3840, 384, deep_ep::layout::InputMode::SharedSmoothInt8>();
    check_capacity<3584, 384, deep_ep::layout::InputMode::SharedSmoothInt8>();
    check_capacity<4096, 640, deep_ep::layout::InputMode::Fp8>();
    check_capacity<3840, 384, deep_ep::layout::InputMode::Fp8>();
    check_capacity<3584, 384, deep_ep::layout::InputMode::Fp8>();
    check_capacity<8192, 1024, deep_ep::layout::InputMode::Fp8>();
    check_capacity<8192, 1024, deep_ep::layout::InputMode::SharedSmoothInt8>();
    modes<32, 1, 16, 1>();
    modes<256, 32, 128, 8>();
    modes<448, 257, 128, 8>();
    modes<480, 32, 128, 8>();
    modes<512, 32, 128, 8>();  // 96 B valid tail -> 128 B.
    modes<544, 32, 128, 8>();  // Exactly 128 B.
    modes<576, 32, 128, 8>();  // 160 B valid tail -> 512 B.
    modes<992, 257, 384, 8>();
    modes<3584, 512, 384, 8>();
    modes<3840, 257, 384, 7>();
    modes<4096, 256, 384, 8>();
    modes<4096, 512, 640, 8>();
    modes<8160, 511, 1024, 1>();
    modes<8192, 512, 1024, 8>();
    all_topk<32, 1, 16>(std::make_integer_sequence<unsigned, 8>{});
    all_topk<3584, 512, 384>(std::make_integer_sequence<unsigned, 8>{});
    all_topk<3840, 257, 384>(std::make_integer_sequence<unsigned, 8>{});
    all_topk<4096, 512, 640>(std::make_integer_sequence<unsigned, 8>{});
    all_topk<8192, 511, 1024>(std::make_integer_sequence<unsigned, 8>{});
}
""")
    binary = tmp_path / "ep16_storage"
    result = subprocess.run([
        compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-I" + str(Path(st.__file__).resolve().parents[2] / "deep_ep/include"),
        str(source), "-o", str(binary),
    ], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    subprocess.run([str(binary)], check=True)


@pytest.mark.parametrize("hidden", [256, 3840, 4096])
def test_ep16_gm_partition_and_urma_addresses(tmp_path, hidden):
    compiler = shutil.which("c++")
    if compiler is None:
        pytest.skip("C++ compiler unavailable")
    root = Path(st.__file__).resolve().parents[2]
    urma = (root / "csrc/ubx/kernels/combine_pair8_urma.h").read_text()
    constants = urma[urma.index("constexpr uint32_t kHidden"):urma.index("#if defined(__CCE_AICORE__)")]
    addresses = urma[urma.index("    __aicore__ static constexpr uint64_t DirectOff"):
                     urma.index("    __aicore__ inline void WaitCredit")]
    source = tmp_path / "ep16_gm_partition.cpp"
    source.write_text(
        "#include <cassert>\n#include <algorithm>\n#include <initializer_list>\n"
        "#include <utility>\n#include <vector>\n"
        "#include <ubx/kernels/combine_pair8_layout.h>\n"
        f"#define DEEPEP_PAIR8_ROW_HIDDEN {hidden}U\n"
        "namespace UbxCombine::PayloadProbe {\n"
        "constexpr uint32_t tileWidth = Pair8Layout::TileWidth(DEEPEP_PAIR8_ROW_HIDDEN);\n}\n"
        "namespace UbxCombine::Pair8Urma {\n" + constants +
        "\nstruct AddressView {\n" + addresses + "\n};\n}\n" + r"""
int main() {
    using namespace deep_ep;
    namespace Mem = UbxCombine::Pair8Layout;
    namespace U = UbxCombine::Pair8Urma;
    using A = U::AddressView;
    constexpr uint64_t mib = 1ULL << 20U;
    static_assert(kEp16DispatchBankBytes == 256U * mib);
    static_assert(kEp16CombineMemBase == 1024U * mib);
    static_assert(kEp16CombineMemBankBytes == 3326U * mib);
    static_assert(U::kUrmaBase == 7676U * mib);
    static_assert(U::kUrmaBase + kEp16CombineUrmaBytes == 8188U * mib);
    static_assert(kEp16FlagTailBytes == 4U * mib);
    static_assert(layout::kEp16MaxSlotBytes == 8704U);
    static_assert(U::kUrmaBatch <= U::kMaxMatched);
    static_assert(U::kScanChunkRows <= U::kScanMaxPerReducer);
    static_assert(U::kUbBytes <= 192U * 1024U);
    for (uint32_t m = 1U; m <= 512U; ++m)
        for (uint32_t global = 0U; global < 16U * m; ++global) {
            const uint32_t source = (global * (((1U << 24U) + m - 1U) / m)) >> 24U;
            assert(source == global / m && global - source * m == global % m);
        }
    for (uint32_t h = 32U; h <= 8192U; h += 32U) {
        assert(Mem::Tiles(h) <= 2U && Mem::TileWidth(h) <= 4096U);
        assert(Mem::PacketBytes(Mem::TileWidth(h)) <= Mem::mailboxBytes);
        for (uint32_t m = 1U; m <= 512U; ++m) {
            for (uint32_t k = 1U; k <= 8U; ++k) {
                for (auto mode : {layout::InputMode::Fp8, layout::InputMode::SharedSmoothInt8}) {
                    const layout::TokenLayout<> token(h, mode);
                    for (uint32_t b : {0U, 1U, 2U}) {
                        const layout::DispatchGMLayout bank(b);
                        assert(bank.Fits(b) && !bank.Fits(3U));
                        assert(bank.recv + uint64_t(16U) * m * token.get_gm_stride() <= bank.mirror);
                        assert(bank.mirror + uint64_t(m) * token.get_gm_stride() <= bank.count_recv);
                        assert(layout::Ep16PlanInbox(b, 0U) == bank.count_relay + 6U * 512U);
                        assert(layout::Ep16PlanInbox(b, 73U) + 512U == bank.end);
                        assert(bank.end + kEp16MaxPeerBiasBytes <= (b + 1ULL) * kEp16DispatchBankBytes);
                    }
                }
            }
        }
    }
    for (uint32_t rank = 0U; rank < 16U; ++rank) {
        const uint64_t bias = uint64_t(rank) * 1024U;
        for (uint32_t core = 0U; core < 56U; ++core) {
            assert(Mem::CounterOffset(core) + bias >= kEp16CombineMemBase);
            assert(Mem::CounterOffset(core) + bias + 32U <= Mem::BankOffset(0U));
        }
        for (uint32_t b : {0U, 1U}) {
            const uint64_t limit = kEp16CombineMemBase + (b + 1ULL) * kEp16CombineMemBankBytes;
            assert(Mem::BankOffset(b) + bias + 2U * kPair8ShapeStripe <= limit);
            for (uint32_t tile : {0U, 1U}) {
                const uint64_t begin = Mem::BankOffset(b) + bias + tile * kPair8ShapeStripe;
                const uint64_t end = begin + uint64_t(Mem::rowsPerStripe) * Mem::mailboxBytes;
                assert(end <= begin + kPair8ShapeStripe);
            }
        }
    }
    using Range = std::pair<uint64_t, uint64_t>;
    auto disjoint = [](std::vector<Range> ranges, uint64_t lo, uint64_t hi) {
        std::sort(ranges.begin(), ranges.end());
        for (const auto& r : ranges) {
            assert(lo <= r.first && r.first < r.second && r.second <= hi);
            lo = r.second;
        }
    };
    std::vector<Range> data, control, scans;
    for (uint32_t b : {0U, 1U}) {
        data.push_back({A::DirectOff(b, 0U, 0U), A::DirectOff(b, 511U, 7U) + U::kRowBytes});
        data.push_back({A::RelayOff(b, 0U, 0U), A::RelayOff(b, 511U, 7U) + U::kRowBytes});
        data.push_back({A::StageOff(b, 0U), A::StageOff(b, 511U) + U::kRowBytes});
        data.push_back({A::RetOff(b, 0U), A::RetOff(b, 511U) + U::kRowBytes});
        data.push_back({A::ExpertStageOff(b, 0U, 0U),
                        A::ExpertStageOff(b, 6U, 2047U) + U::kRowBytes});
    }
    // Credit banks are interleaved by peer, so check their full shared region.
    control.push_back({A::EpochOff(0U), A::EpochOff(55U) + U::kLine});
    control.push_back({A::EpochSrcOff(0U), A::EpochSrcOff(55U) + U::kLine});
    control.push_back({A::CreditOff(0U, 0U), A::CreditOff(15U, 1U) + U::kLine});
    control.push_back({A::ConsumerDoneOff(0U, 0U), A::ConsumerDoneOff(1U, 55U) + U::kLine});
    control.push_back({A::WaveRelayOff(0U, 0U, 0U), A::WaveRelayOff(1U, 15U, 7U) + U::kLine});
    control.push_back({A::WaveDirectOff(0U, 0U, 0U), A::WaveDirectOff(1U, 15U, 7U) + U::kLine});
    control.push_back({A::WaveStage1Off(0U, 0U), A::WaveStage1Off(1U, 7U) + U::kLine});
    control.push_back({A::PartialDoneOff(0U, 0U, 0U), A::PartialDoneOff(1U, 31U, 7U) + U::kLine});
    control.push_back({A::PartialWaveReadyOff(0U, 0U), A::PartialWaveReadyOff(1U, 7U) + U::kLine});
    control.push_back({A::WaveRelayReadyOff(0U, 0U, 0U), A::WaveRelayReadyOff(1U, 7U, 15U) + U::kLine});
    control.push_back({A::WaveFinalReadyOff(0U, 0U, 0U), A::WaveFinalReadyOff(1U, 7U, 15U) + U::kLine});
    control.push_back({A::StageReadyOff(0U, 0U, 0U), A::StageReadyOff(1U, 6U, 15U) + U::kLine});
    control.push_back({A::ScanMetaOff(0U, 0U), A::ScanMetaOff(1U, 31U) + 64U});
    control.push_back({A::StageW0ProgOff(0U, 0U), A::StageW0ProgOff(1U, 6U) + U::kLine});
    disjoint(data, 0U, U::kControlOffset);
    disjoint(control, U::kControlOffset, U::kScanDataOffset);
    for (uint32_t b : {0U, 1U}) {
        scans.push_back({A::ScanDataOff(b, 0U, 0U),
                         A::ScanDataOff(b, 15U, 31U) + 2048U * sizeof(uint32_t)});
        scans.push_back({A::ScanCompactOff(b, 0U, 0U),
                         A::ScanCompactOff(b, 15U, 31U) + 32U * sizeof(uint32_t)});
    }
    disjoint(scans, U::kScanDataOffset, kEp16CombineUrmaBytes);
    assert(A::ScanCompactOff(1U, 15U, 31U) + 128U == 492U * mib + 128U * 1024U);
    assert(U::kUrmaBase + A::ScanCompactOff(1U, 15U, 31U) + 128U <
           kEpServerDedupPeerBytes - kEp16FlagTailBytes);
}
""")
    binary = tmp_path / "ep16_gm_partition"
    result = subprocess.run([
        compiler, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
        "-I" + str(root / "deep_ep/include"), "-I" + str(root / "csrc"),
        str(source), "-o", str(binary),
    ], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    subprocess.run([str(binary)], check=True)


def test_unique_routes_and_expanded_counts():
    routes = st.make_routes(16, 8, 8, 128, 42)
    assert all(len(set(row)) == 8 for rows in routes for row in rows)
    assert sum(len(rows) for rank in range(16) for rows in st.expert_entries(routes, 128, 16, rank)) == 16 * 8 * 8


def test_kernel_csv_contract(tmp_path):
    path = tmp_path / "kernel_details.csv"
    path.write_text(
        "Op Name,Task Duration(us),Start Time(us)\ncombine_server_dedup_kernel,4,20\ncombine_server_dedup_kernel,2,10\ncombine_server_dedup_kernel_v1,99,1\nHcomAllGather,99,1\n"
    )
    assert st.kernel_durations(tmp_path, "combine_server_dedup_kernel", 2) == [2, 4]
    with pytest.raises(ValueError, match="expected 3"):
        st.kernel_durations(tmp_path, "combine_server_dedup_kernel", 3)
    path.write_text("Name,Duration(us)\ncombine_server_dedup_kernel,nan\n")
    with pytest.raises(ValueError, match="Invalid kernel duration"):
        st.kernel_durations(tmp_path, "combine_server_dedup_kernel", 1)


def test_dispatch_profiler_entries_and_stable_tail(tmp_path):
    entry = st.DISPATCH_LOGICAL_NAME
    # Reverse CSV order to check timestamp ordering before last-50 selection.
    rows = [f"void {entry}(),{i},{i}" for i in range(100, 0, -1)]
    rows += [f"{name},999,0" for name in (
        "dispatch_server_dedup_kernel_bf16_g8",
        "dispatch_server_dedup_kernel_unknown_g4",
        "dispatch_server_dedup_kernel_bf16_g4_suffix",
        "dispatch_server_dedup_kernel_suffix",
        "prefix_dispatch_server_dedup_kernel_bf16_g4",
        "combine_server_dedup_kernel",
        "HcomAllReduce",
    )]
    (tmp_path / "kernel_details.csv").write_text(
        "Name,Duration(us),Start Time(us)\n" + "\n".join(rows))
    samples = st.kernel_durations(tmp_path, "dispatch_server_dedup_kernel", 100)
    assert samples == list(range(1, 101))
    result = st.summarize_kernel([samples], "dispatch_server_dedup_kernel", 50)
    assert result["ranks"][0]["samples"] == 50
    assert result["ranks"][0]["mean_us"] == 75.5
    with pytest.raises(ValueError, match="expected 101"):
        st.kernel_durations(tmp_path, "dispatch_server_dedup_kernel", 101)


@pytest.mark.parametrize("second", [
    "dispatch_server_dedup_kernel [task=2]",
    "void dispatch_server_dedup_kernel()",
])
def test_dispatch_profiler_rejects_different_task_names(tmp_path, second):
    (tmp_path / "kernel_details.csv").write_text(
        "Name,Duration(us)\ndispatch_server_dedup_kernel,2\n"
        f"{second},3\n")
    with pytest.raises(ValueError, match="Mixed dispatch profiler task names"):
        st.kernel_durations(tmp_path, "dispatch_server_dedup_kernel", 2)


def test_tail_stats_and_reports(tmp_path):
    perf = st.summarize_kernel([[100, 2, 4], [1, 4, 8]], "dispatch_server_dedup_kernel", 2)
    assert perf["slowest_rank"] == 1 and perf["max_rank_mean_kernel_us"] == 6
    assert perf["ranks"][0]["samples"] == 2 and perf["ranks"][0]["kernel_us"] == [100, 2, 4]
    result = {"case_id": 0, "config": {"B": 8}, "route": "normal", "dispatch": perf}
    st.write_reports(tmp_path, {"results": [result]})
    assert json.loads((tmp_path / "summary.json").read_text())["results"] == [result]
    with (tmp_path / "ranks.csv").open() as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == 2 and rows[1]["mean_us"] == "6"


def test_json_config_and_cli_override(tmp_path):
    with socket.socket() as listener:
        listener.bind(("", 0))
        port = listener.getsockname()[1]
    path = tmp_path / "config.json"
    path.write_text(
        json.dumps(
            {
                "hosts": ["host0", "host1"],
                "loops": 7,
                "shmem_port": port,
                "matrix": {"num_tokens": [8, 16], "do_cpu_sync": [False, True]},
            }
        )
    )
    args = st.parse_args(["--config", str(path), "--num-tokens", "32"])
    assert args.num_iters == 7 and args.master_addr == "host0" and args.num_nodes == 2
    assert args.shmem_ip_port == f"tcp://host0:{port}"
    assert len(list(st.matrix_cases(args))) == 2 and args.num_tokens == 32
    result = subprocess.run(
        [sys.executable, st.__file__, "--config", str(path), "--plan"], capture_output=True, text=True, check=True
    )
    assert json.loads(result.stdout)["case_count"] == 4
    path.write_text('{"matrix": {"bogus": [1]}}')
    with pytest.raises(ValueError, match="matrix supports only"):
        st.parse_args(["--config", str(path)])


def test_help_without_device_import():
    result = subprocess.run([sys.executable, st.__file__, "--help"], capture_output=True, text=True, check=True)
    assert "--skip-perf-test" in result.stdout and "--without-buffer-group" in result.stdout


def test_cartesian_product_covers_all_axes_and_scalar_cases():
    args = st.make_parser().parse_args([
        "--num-tokens", "8", "16", "--dtype", "bf16", "fp8",
        "--num-experts", "64", "128", "--hidden", "4096", "7168",
        "--num-topk", "4", "8", "--do-cpu-sync", "0", "1",
    ])
    cases = list(st.matrix_cases(args))
    assert len(cases) == 64
    assert len({tuple(getattr(case, key) for key in st.MATRIX_FIELDS) for case in cases}) == 64
    assert st.validate_args(args, 16) == 512
    assert all(st.validate_args(case, 16) == 512 for case in cases)
    assert cases[0].num_tokens == 8 and cases[-1].num_tokens == 16
    assert cases[0].do_cpu_sync == 0 and cases[1].do_cpu_sync == 1
    assert isinstance(args.num_tokens, list)  # Expansion must not mutate parser input.
    assert args.num_max_tokens_per_rank == 512


@pytest.mark.parametrize(
    "extra,capacities",
    [
        ([], [512, 512, 512]),
        (["--num-max-tokens-per-rank", "256"], [256, 256, 256]),
        (["--fresh-buffer-per-case"], [512, 512, 512]),
    ],
)
def test_batch_sweep_capacity_matches_native_preflight(extra, capacities):
    args = st.parse_args(["--num-tokens", "64", "1", "128", *extra])
    cases = list(st.matrix_cases(args))
    dispatch, combine = [], []
    native = SimpleNamespace(
        low_latency_layout=lambda *shape: dispatch.append(shape) or {},
        low_latency_combine_tiling=lambda *shape: combine.append(shape),
    )
    st.validate_native_cases(native, cases, 16)
    assert [st.validate_args(case, 16) for case in cases] == capacities
    assert [shape[1] for shape in dispatch] == capacities
    assert [shape[1] for shape in combine] == [64, 1, 128]
    assert [shape[-1] for shape in combine] == capacities


@pytest.mark.parametrize("fresh", [False, True])
def test_worker_batch_sweep_buffer_and_control_lifecycle(monkeypatch, tmp_path, fresh):
    from contextlib import nullcontext
    from unittest.mock import Mock

    for name in ("RANK", "WORLD_SIZE", "LOCAL_RANK", "LOCAL_WORLD_SIZE"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("DEEPEP_LL_BACKEND", "rdma")
    control = SimpleNamespace(close=Mock(), abort=Mock())
    store_factory = Mock(return_value=control)
    dist = SimpleNamespace()
    torch = SimpleNamespace(
        distributed=dist, npu=SimpleNamespace(set_device=Mock()),
        set_num_threads=Mock(), no_grad=nullcontext,
    )
    monkeypatch.setitem(sys.modules, "torch", torch)
    monkeypatch.setitem(sys.modules, "torch.distributed", dist)
    monkeypatch.setitem(sys.modules, "torch_npu", SimpleNamespace())
    monkeypatch.setitem(sys.modules, "deep_ep._store", SimpleNamespace(
        StoreGroup=SimpleNamespace(from_env=store_factory),
    ))
    native = SimpleNamespace(
        dispatch_low_latency=Mock(),
        low_latency_core_config=lambda: {"active_aiv": 56},
        low_latency_implementation="ndr-hns1825",
        low_latency_rdma_enabled=True,
        low_latency_ranks_per_group=4,
        low_latency_core_protocol="test",
        low_latency_layout=lambda *shape: {},
        low_latency_combine_tiling=lambda *shape: None,
    )
    monkeypatch.setitem(sys.modules, "deep_ep._native", SimpleNamespace(require_native=lambda _: native))
    buffers, calls = [], []

    def create_buffer(**kwargs):
        buffer = SimpleNamespace(destroy=Mock(), capacity=kwargs["num_max_tokens_per_rank"])
        assert kwargs["group"] is control
        buffers.append(buffer)
        return buffer

    installed = SimpleNamespace(__file__="/installed/deep_ep/__init__.py", ElasticBuffer=create_buffer)
    monkeypatch.setattr(st.runpy, "run_path", lambda _: {"_import_installed_deep_ep": lambda: installed})
    monkeypatch.setattr(st, "host_gather", lambda args, value, phase: [value] * 16)
    monkeypatch.setattr(st, "agree_check", lambda check, args, rank: check())

    def run_case(buffer, args, rank, world, m, mode):
        assert buffer.capacity == m
        calls.append((buffer, args.num_tokens, m))
        return {"config": st.case_config(args, m), "route": mode, "correctness": "passed", "backend": "ll"}

    monkeypatch.setattr(st, "run_case", run_case)
    args = st.parse_args([
        "--num-processes", "16", "--num-tokens", "64", "1", "128",
        "--output-dir", str(tmp_path), "--run-name", "batch-sweep", "--skip-perf-test",
        *(["--fresh-buffer-per-case"] if fresh else []),
    ])
    st.worker(0, args)
    store_factory.assert_called_once()
    control.close.assert_called_once()
    control.abort.assert_not_called()
    assert len(buffers) == (3 if fresh else 1)
    assert [b for _, b, _ in calls] == [64, 1, 128]
    assert [m for _, _, m in calls] == [512] * 3
    assert all(buffer is buffers[index if fresh else 0] for index, (buffer, _, _) in enumerate(calls))
    for buffer in buffers:
        buffer.destroy.assert_called_once()


def test_matrix_dedup_and_invalid_member():
    args = st.make_parser().parse_args(["--num-tokens", "8", "8", "16"])
    assert [case.num_tokens for case in st.matrix_cases(args)] == [8, 16]
    args = st.make_parser().parse_args(["--num-tokens", "8", "513"])
    with pytest.raises(ValueError, match="Unsupported LL combination"):
        st.validate_args(args, 16)


def test_native_preflight_dispatch_and_combine():
    calls = []
    native = SimpleNamespace(
        low_latency_layout=lambda *shape: {} if shape[2] == 4096 else None,
        low_latency_combine_tiling=lambda *shape: calls.append(shape),
    )
    args = st.make_parser().parse_args(["--dtype", "fp8", "--hidden", "4096", "7168"])
    with pytest.raises(ValueError, match="dispatch layout rejected"):
        st.validate_native_cases(native, list(st.matrix_cases(args)), 16)
    assert calls == [(16, 16, 4096, 8, 128, "bfloat16", 512)]
    native.low_latency_layout = lambda *shape: {}

    def reject_combine(*shape):
        raise ValueError("combine UB exceeded")

    native.low_latency_combine_tiling = reject_combine
    with pytest.raises(ValueError, match="combine UB exceeded"):
        st.validate_native_cases(native, list(st.matrix_cases(args)), 16)


def test_case_progress_identifies_failure(tmp_path):
    args = st.parse_args(["--num-tokens", "16", "--do-cpu-sync", "0"])
    args.case_id = 7
    args.run_directory = str(tmp_path)
    st.record_case_progress(args, 3, 16, "normal", "combine.profile")
    st.record_case_progress(args, 3, 16, "normal", "failed", RuntimeError("device failure"))
    path = tmp_path / "case_00007/normal/progress_rank_003.jsonl"
    rows = [json.loads(line) for line in path.read_text().splitlines()]
    assert rows[-1]["case_id"] == 7 and rows[-1]["rank"] == 3
    assert rows[-1]["failed_phase"] == "combine.profile"
    assert rows[-1]["config"]["do_cpu_sync"] is False
    assert rows[-1]["error"] == "RuntimeError: device failure"


def test_case_result_omits_raw_samples_without_changing_statistics():
    result = {"case_id": 1}
    for operation in ("dispatch", "combine"):
        result[operation] = st.summarize_kernel([[2, 4], [4, 8]], operation, 0)
    summary = st.case_result_summary(result)
    for operation in ("dispatch", "combine"):
        assert all("kernel_us" not in row for row in summary[operation]["ranks"])
        assert result[operation]["ranks"][0]["kernel_us"] == [2, 4]
        assert summary[operation]["max_rank_mean_kernel_us"] == 6
        assert summary[operation]["ranks"][0]["mean_us"] == 3


def test_explicit_endpoints_required():
    with socket.socket() as listener:
        listener.bind(("", 0))
        port = str(listener.getsockname()[1])
    args = st.parse_args([])
    assert args.master_addr is None and args.master_port is None and args.shmem_ip_port is None
    with pytest.raises(ValueError, match="Explicit"):
        st.configure_endpoints(args, {})
    with pytest.raises(ValueError, match="Explicit"):
        st.configure_endpoints(args, {"MASTER_ADDR": "host0", "MASTER_PORT": port})
    env = {"MASTER_ADDR": "host0", "MASTER_PORT": port, "DEEPEP_SHMEM_ENDPOINT": f"tcp://host0:{port}"}
    st.configure_endpoints(args, env)
    explicit = st.parse_args(["--master-addr", "host1", "--master-port", port, "--shmem-port", port])
    st.configure_endpoints(explicit, env)
    assert env == {"MASTER_ADDR": "host1", "MASTER_PORT": port, "DEEPEP_SHMEM_ENDPOINT": f"tcp://host1:{port}"}
    explicit.master_port = 0
    with pytest.raises(ValueError, match="Invalid master_port"):
        st.configure_endpoints(explicit, {})


def test_json_fp8_scale_matrix_covers_sync_modes(tmp_path):
    config = tmp_path / "fp8.json"
    config.write_text(
        json.dumps(
            {
                "num_nodes": 2,
                "matrix": {
                    "dtype": ["fp8"],
                    "fp8_scale_dtype": ["int32", "float32"],
                    "do_cpu_sync": [0, 1],
                },
            }
        )
    )
    args = st.parse_args(["--config", str(config)])
    cases = list(st.matrix_cases(args))
    assert {(case.fp8_scale_dtype, case.do_cpu_sync) for case in cases} == {
        (scale, sync) for scale in ("int32", "float32") for sync in (0, 1)
    }
    assert all(
        st.case_config(case, st.validate_args(case, 16))["fp8_scale_dtype"] == case.fp8_scale_dtype for case in cases
    )


@pytest.mark.parametrize("iterations", [1, 40, 41, 100, 101])
def test_exp_prefix_stays_fixed_independent_of_operator_iterations(iterations):
    args = st.parse_args(["--num-iters", str(iterations)])
    assert (args.delay_exp_before, args.delay_exp_after) == (100, 0)
    st.validate_args(args, 16)


def test_delay_defaults_honor_json_and_explicit_overrides(tmp_path):
    path = tmp_path / "delay.json"
    path.write_text(json.dumps({"loops": 100, "delay_exp_before": 100}))
    args = st.parse_args(["--config", str(path)])
    assert (args.delay_exp_before, args.delay_exp_after) == (100, 0)
    st.validate_args(args, 16)
    args = st.parse_args(["--config", str(path), "--num-iters", "80", "--delay-exp-after", "7"])
    assert (args.delay_exp_before, args.delay_exp_after) == (100, 7)
    with pytest.raises(ValueError, match="Reference profiler requires"):
        st.validate_args(args, 16)


@pytest.mark.parametrize('count', [200, 0, 1, 99, 101])
def test_cannot_change_the_fixed_exp100_prefix(count):
    args = st.parse_args(['--delay-exp-before', str(count)])
    with pytest.raises(ValueError, match='fixed batch'):
        st.validate_args(args, 16)


def _wait_rows(iterations, cores, stride, table, batch_tag=1):
    return [
        [[table[index] - 1_000, table[index] + 10, batch_tag, core] + [0] * (stride - 4)
         for core in range(cores)]
        for index in range(iterations)
    ]


def test_wait_record_evidence_needs_a_128_byte_slot():
    table = [10 ** 6 * (index + 1) for index in range(4)]
    rows = _wait_rows(4, 3, 16, table)
    evidence = st.validate_wait_records(rows, iterations=4, cores=3, words=4, stride_words=16,
                                        batch_tag=1, table=table, rank=0, label="replay")
    assert len(evidence["local_release"]) == 4 and evidence["core_skew"] == [0, 0, 0, 0]

    narrow = [[slot[:4] for slot in node] for node in rows]
    with pytest.raises(RuntimeError, match="slot width"):
        st.validate_wait_records(narrow, iterations=4, cores=3, words=4, stride_words=16,
                                 batch_tag=1, table=table, rank=0, label="replay")

    for node, core, word, value, error in [
        (2, 1, 0, -1, "no wait record"),
        (1, 2, 3, 1, "not this call"),
        (1, 0, 1, table[1] - 5, "released early"),
        (0, 0, 0, table[0] + 5, "entered after its deadline"),
    ]:
        invalid = _wait_rows(4, 3, 16, table)
        invalid[node][core][word] = value
        with pytest.raises(RuntimeError, match=error):
            st.validate_wait_records(invalid, iterations=4, cores=3, words=4, stride_words=16,
                                     batch_tag=1, table=table, rank=0, label="replay")

    # The capture pass has no deadlines yet, so it only proves completeness.
    st.validate_wait_records(_wait_rows(4, 3, 16, table), iterations=4, cores=3, words=4,
                             stride_words=16, batch_tag=1, table=None, rank=0, label="capture")


def test_wait_table_contract_rejects_the_previous_abi():
    native = SimpleNamespace(
        low_latency_clock_wait_record_words=4,
        low_latency_clock_wait_record_fields=["enter", "release", "batch", "core"],
        low_latency_clock_wait_schema=2,
        low_latency_clock_wait_record_stride_words=16,
        low_latency_clock_wait_record_stride_bytes=128,
        low_latency_clock_wait_record_alignment_bytes=128,
        low_latency_clock_wait_arg_bytes=40,
        low_latency_clock_cycles_per_second=1_000_000_000,
        low_latency_clock_wait_table=lambda: None,
    )
    assert st.clock_wait_table_contract(native) == (4, 16)
    native.low_latency_clock_wait_schema = 1
    native.low_latency_clock_wait_record_stride_words = 4
    native.low_latency_clock_wait_record_stride_bytes = 32
    native.low_latency_clock_wait_record_alignment_bytes = 32
    with pytest.raises(RuntimeError, match="schema 2"):
        st.clock_wait_table_contract(native)


def test_reference_base_is_ahead_of_every_rank():
    models = [
        {"rank": 0, "l0": 1_000, "r0": 1_000, "alpha_num": 1, "alpha_den": 1,
         "windows": [{"l": 1_000, "r": 1_000}]},
        {"rank": 1, "l0": 900, "r0": 1_200, "alpha_num": 1, "alpha_den": 1,
         "windows": [{"l": 1_100, "r": 1_400}]},
    ]
    assert st.reference_base(models, 200_000) == 1_400 + 200_000 * 1000


def test_graph_calibration_arguments_are_bounded():
    base = ["--clock-align", "--clock-align-mode", "graph", "--dispatch-only", "--do-cpu-sync", "0",
            "--num-processes", "16"]
    assert st.validate_args(st.parse_args(base), 16) == 512
    for extra in (["--clock-align-calibration-windows", "0"],
                  ["--clock-align-calibration-gap-secs", "-1"],
                  ["--clock-align-model-max-age-secs", "0"]):
        with pytest.raises(ValueError):
            st.validate_args(st.parse_args(base + extra), 16)


def _profiler_csv(path, rows):
    path.write_text("Name,Duration(us),Start Time(us)\n" + "\n".join(rows))


def test_profiler_admits_both_aot_and_jit_dispatch_names(tmp_path):
    for name in ("dispatch_server_dedup_kernel", "dispatch_jit"):
        rows = []
        for index in range(100):
            rows.append(f"clock_wait_table,1,{index * 200}")
            rows.append(f"{name},{index + 2},{index * 200 + 1}")
        _profiler_csv(tmp_path / "kernel_details.csv", rows)
        expected = list(range(2, 102))
        assert st.kernel_durations(tmp_path, st.DISPATCH_LOGICAL_NAME, 100) == expected
        assert st.graph_replay_perf(tmp_path, 100, "dispatch") == expected
        records = st.profiler_kernel_records(tmp_path, st.DISPATCH_PROFILER_ENTRIES)
        dispatches = [row for row in records if row["logical"] == st.DISPATCH_LOGICAL_NAME]
        assert dispatches[0]["entry"] == name and dispatches[0]["name"] == name
        assert dispatches[0]["source"].endswith("kernel_details.csv")


def test_profiler_rejects_wrong_counts_wait_gaps_and_extra_tasks(tmp_path):
    path = tmp_path / "kernel_details.csv"
    pairs = [(f"clock_wait_table,1,{i * 200}", f"dispatch_jit,40,{i * 200 + 1}") for i in range(100)]

    near = [f"clock_wait_table_v1,1,{i * 200}" for i in range(100)]
    near += [f"dispatch_jit_suffix,40,{i * 200 + 1}" for i in range(100)]
    for rows, count, error in [
        ([row for pair in pairs[:99] for row in pair], 100, "expected 100"),
        ([pair[1] for pair in pairs], 100, "0 waits"),
        (["clock_wait_table,1,0", "clock_wait_table,1,10",
          "dispatch_jit,40,20", "dispatch_jit,40,30"], 2, "alternate"),
        (near, 100, "expected 100"),
    ]:
        _profiler_csv(path, rows)
        with pytest.raises(ValueError, match=error):
            st.graph_replay_perf(tmp_path, count, "dispatch")

    _profiler_csv(path, [row for pair in pairs for row in pair] * 2)
    with pytest.raises(ValueError, match="expected 100"):
        st.kernel_durations(tmp_path, st.DISPATCH_LOGICAL_NAME, 100)


def test_peer_budget_takes_the_worst_two_of_one_iteration():
    payloads = [dict(rank=0, error_ns=[4], release=[10]), dict(rank=1, error_ns=[1000], release=[20])]
    summary = st.check_submit_budget(payloads, 2, 1, None, "test", 0)
    assert summary["global_max_error_ns"] == 1000
    assert summary["pair_error_bounds_ns"] == [1004]
    assert summary["pair_error_bound_ns_max"] == 1004
    assert summary["accuracy_status"] == "reported_only"

    swapped = [dict(rank=0, error_ns=[1000], release=[10]), dict(rank=1, error_ns=[4], release=[20])]
    assert st.check_submit_budget(swapped, 2, 1, None, "test", 0)["pair_error_bounds_ns"] == [1004]

    two = [dict(rank=0, error_ns=[4, 1000], release=[1, 2]),
           dict(rank=1, error_ns=[1000, 4], release=[3, 4])]
    summary = st.check_submit_budget(two, 2, 2, None, "test", 0)
    assert summary["pair_error_bounds_ns"] == [1004, 1004]
    assert summary["pair_error_bound_ns_max"] == 1004

    single = st.check_submit_budget([dict(rank=0, error_ns=[7], release=[1])], 1, 1, None, "test", 0)
    assert single["pair_error_bounds_ns"] == [0] and single["global_max_error_ns"] == 7


def test_peer_budget_rejects_bad_payloads_and_threshold_breaches():
    good = [dict(rank=0, error_ns=[4], release=[10]), dict(rank=1, error_ns=[1000], release=[20])]
    with pytest.raises(RuntimeError, match="2 ranks"):
        st.check_submit_budget(good[:1], 2, 1, None, "test", 0)
    with pytest.raises(RuntimeError, match="rank order"):
        st.check_submit_budget([dict(rank=1), dict(rank=0)], 2, 1, None, "test", 0)
    with pytest.raises(RuntimeError, match="length"):
        st.check_submit_budget([dict(rank=0, error_ns=[4, 5]), dict(rank=1, error_ns=[1])],
                               2, 1, None, "test", 0)
    with pytest.raises(RuntimeError, match="invalid"):
        st.check_submit_budget([dict(rank=0, error_ns=[-4]), dict(rank=1, error_ns=[1])],
                               2, 1, None, "test", 0)
    with pytest.raises(RuntimeError, match="exceeds"):
        st.check_submit_budget(good, 2, 1, 1000, "test", 0, replay_id=2)


def _fake_windows(rank, count=3):
    base = 10 ** 12
    span = 5 * 10 ** 9
    return [dict(window=index, rank=rank, l=base + index * span, r=base + index * span,
                 error_cycles=9_000, round_trip_cycles=18_000, sequence=0,
                 valid_samples=64, rejected_samples=0) for index in range(count)]


def test_model_admission_names_the_failing_phase():
    models = [st.ll_clock_model.fit_model(_fake_windows(rank), rank) for rank in range(2)]
    st.validate_clock_models(models, 2, "reanchor", 1, 2)
    models[1] = dict(rank=1)
    with pytest.raises(RuntimeError, match=r"phase=reanchor rank=1 replay=2.*missing"):
        st.validate_clock_models(models, 2, "reanchor", 1, 2)


def test_capture_records_are_only_written_by_the_probe_replay():
    table = [10 ** 6 * (index + 1) for index in range(2)]
    records = [[[-1] * 16 for _ in range(2)] for _ in range(2)]

    def clear():
        for node in records:
            for slot in node:
                slot[:] = [-1] * 16

    def replay():
        for index, node in enumerate(records):
            for core, slot in enumerate(node):
                slot[0] = table[index] - 1000
                slot[1] = table[index] + 10
                slot[2] = 1
                slot[3] = core

    st.assert_records_untouched(records, 0, "capture")
    probe = st.probe_capture_records(clear, replay, lambda: records, iterations=2, cores=2,
                                     words=4, stride_words=16, batch_tag=1, rank=0)
    assert len(probe["local_release"]) == 2

    def missing():
        replay()
        records[1][1][0] = -1

    with pytest.raises(RuntimeError, match="probe_replay"):
        st.probe_capture_records(clear, missing, lambda: records, iterations=2, cores=2,
                                 words=4, stride_words=16, batch_tag=1, rank=0)

    written = [[[-1] * 16 for _ in range(2)] for _ in range(2)]
    written[0][0][0] = 5
    with pytest.raises(RuntimeError, match="already has a record"):
        st.assert_records_untouched(written, 0, "capture")


def test_graph_output_checks_every_node_against_the_route():
    entries = [[(0, 0), (0, 1), (1, 0), (1, 1)], [(2, 0)]]
    # Two local experts times three source ranks: statuses are expert-major and
    # cumulative, which is neither the per-expert count nor a padded row count.
    expected = [2, 4, 4, 4, 4, 5]
    assert st.expected_send_counts(entries, 3) == expected

    def output(values):
        counts = SimpleNamespace(cpu=lambda: SimpleNamespace(tolist=lambda: list(values)))
        return (None, None, None, SimpleNamespace(send_counts=counts), None)

    captured = [output(expected) for _ in range(3)]
    st.verify_graph_outputs(captured, expected, None, 0, 0)

    stale = [output(expected), output([-1] * len(expected))]
    with pytest.raises(AssertionError, match="replay 1 node 1"):
        st.verify_graph_outputs(stale, expected, None, 0, 1)

    mixed = [output(expected), output([2, 4, 4, 4, 4, 4]), output(expected)]
    with pytest.raises(AssertionError, match="node 1 count output differs at 5"):
        st.verify_graph_outputs(mixed, expected, None, 0, 0)


def test_ep32_truncated_export_preserves_waits_and_rejects_partial_profile(tmp_path, monkeypatch):
    args = SimpleNamespace(group_backend="tcpstore", ep32_stages=True, clock_align=True,
                           clock_align_mode="graph", skip_check=False, smooth="shared", num_topk=8, hidden=4096)
    rows = [[[10, 21, 77, 0]] for _ in range(10)]
    trace = tmp_path / "replay_00"
    trace.mkdir()
    csv_file = trace / "kernel_details.csv"
    _profiler_csv(csv_file, ["deepep_clock_sync_kernel,90900,0"] + ["FillAiCore_Fill,1,1"] * 11)
    statuses = []

    def gather(args, local, label):
        assert label == "check.status"
        statuses.append(local)
        return [local] + [None] * 31

    monkeypatch.setattr(st, "host_gather", gather)

    def check():
        return st.check_graph_replay(tmp_path, 0, "dispatch", True, lambda: 10, rows, args=args,
                                     rank=0, world=32, iterations=10, cores=1, words=4, stride_words=4,
                                     batch_tag=77, table=[20] * 10)

    with pytest.raises(AssertionError, match="0 waits and 0 dispatch tasks") as exc:
        check()
    assert not isinstance(exc.value, st.AccuracyFailure)
    saved = json.loads((tmp_path / "replay_00_failure.json").read_text())
    assert saved["records"] == rows and saved["waits_verified"] and saved["outputs_checked"] == 10
    assert len(statuses) == 1 and statuses[0].startswith("ValueError:")
    _profiler_csv(csv_file, [s for i in range(10) for s in
                             (f"clock_wait_table,1,{i*50}", f"dispatch_jit,35,{i*50+1}")])
    evidence, checked, samples = check()
    assert evidence["local_release"] == [21] * 10 and checked == 10 and samples == [35] * 10
    assert statuses[-1] is None


def test_profiler_replays_inside_the_active_step(tmp_path, monkeypatch):
    events = []
    state = {"action": "none", "now": 0, "deadline": None}

    class FakeProfile:
        def __enter__(self):
            state["now"] += 3  # startup can exceed the two-second replay lead
            state["action"] = "active"
            events.append("start_trace")
            return self

        def __exit__(self, *exc):
            events.append("finalize")
            state["action"] = "none"
            return False

        def step(self):
            events.append(f"step:{state['action']}")
            if state["action"] == "active":
                state["action"] = "none"

    class FakeGraph:
        def replay(self):
            events.append(f"replay:{state['action']}")
            if state["deadline"] is not None:
                assert state["deadline"] > state["now"]

    class FakeStreamContext:
        def __enter__(self):
            events.append("stream_enter")
            return None

        def __exit__(self, *exc):
            return False

    fake_torch = SimpleNamespace(npu=SimpleNamespace(
        stream=lambda stream: FakeStreamContext(),
        synchronize=lambda: events.append("synchronize")))
    fake_npu = SimpleNamespace(profiler=SimpleNamespace(
        profile=lambda **kwargs: FakeProfile(),
        schedule=lambda **kwargs: None,
        tensorboard_trace_handler=lambda path: None,
        _ExperimentalConfig=lambda **kwargs: None,
        AiCMetrics=SimpleNamespace(PipeUtilization=None),
        ProfilerLevel=SimpleNamespace(Level1=None),
        ExportType=SimpleNamespace(Text=None)))
    monkeypatch.setitem(sys.modules, "torch", fake_torch)
    monkeypatch.setitem(sys.modules, "torch_npu", fake_npu)

    st.replay_with_profile(FakeGraph(), object(), tmp_path / "profile")
    assert events == ["start_trace", "stream_enter", "replay:active", "synchronize",
                      "step:active", "finalize"]

    windows = _fake_windows(0)
    model = st.ll_clock_model.fit_model(windows, 0)
    initial_cycle = windows[-1]["l"]
    args = SimpleNamespace(clock_align_model_max_age_secs=600, clock_align_calibration_windows=3)

    def fresh_window(*args):
        events.append("anchor")
        cycle = initial_cycle + state["now"] * 1_000_000_000
        return dict(windows[-1], window=3, l=cycle, r=cycle, error_cycles=0, round_trip_cycles=0)

    def gather(args, payload, key):
        events.append("ready" if ".graph.ready." in key else "anchor_gather")
        return [payload]

    monkeypatch.setattr(st, "clock_window", fresh_window)
    monkeypatch.setattr(st, "host_gather", gather)

    def prepare():
        assert state["action"] == "active"
        # Choosing a base after startup still fails if its device anchor is old.
        stale = st.reference_base([model], 2_000_000)
        assert stale < initial_cycle + state["now"] * 1_000_000_000
        fresh, models, raw, reanchor = st.refresh_graph_clock_model({}, args, "dispatch", 0, model, 1, 0)
        assert raw is None and reanchor["accepted"] and fresh["l0"] > model["l0"]
        state["deadline"] = (st.reference_base(models, 2_000_000) - initial_cycle) / 1_000_000_000
        events.append("prepare_deadline")

    events.clear()
    st.replay_with_profile(FakeGraph(), object(), tmp_path / "prepared", prepare=prepare)
    assert events == ["start_trace", "ready", "anchor", "anchor_gather", "prepare_deadline", "stream_enter", "replay:active",
                      "synchronize", "step:active", "finalize"]

    events.clear()
    state["action"] = "none"
    state["deadline"] = None
    with FakeProfile():
        FakeProfile().step()
        FakeGraph().replay()
    assert "replay:none" in events


def test_ep32_cold_graph_plan(monkeypatch, tmp_path):
    monkeypatch.delenv("SPOT_CACHE_LIB", raising=False)
    args = st.parse_args(["--backend", "rdma", "--clock-align", "--clock-align-mode", "graph",
                          "--smooth", "shared", "--num-processes", "16", "--num-nodes", "2"])
    assert st.ep32_cache_path(args, 32) == "libspot_cache_flush.so"
    assert st.ep32_cache_path(args, 16) is None
    monkeypatch.setenv("SPOT_CACHE_LIB", "/opt/cache.so")
    assert st.ep32_cache_path(args, 32) == "/opt/cache.so"
    script = Path(__file__).parents[1] / "ubx" / "run_ep32_r20.sh"
    monkeypatch.setenv("PYTHON", sys.executable)
    plan = json.loads(subprocess.check_output(["bash", script, "--plan"]))
    assert [x["B"] for x in plan["cases"]] == [32, 64, 128]
    assert plan["sampling"]["ep32_stages"] and not plan["sampling"]["ep32_warm_compare"]
    stub = tmp_path / "capture"
    stub.write_text('#!/bin/sh\ntest "$1" = "-m" || test -z "$EP32_DISPATCH_SWEEP" || exit 1\nprintf "%s\\n" "$@"\n')
    stub.chmod(0o755)
    for k, v in dict(PYTHON=str(stub), MASTER_ADDR="127.0.0.1", MASTER_PORT="29352", NODE_RANK="1",
                     DEEPEP_SHMEM_ENDPOINT="loopback", SPOT_CACHE_LIB=str(stub)).items():
        monkeypatch.setenv(k, v)
    wheel = tmp_path / "r33.whl"
    wheel.touch()
    monkeypatch.setenv("EP32_WHEEL", str(wheel))
    monkeypatch.setenv("TMPDIR", str(tmp_path))
    monkeypatch.setenv("EP32_DISPATCH_SWEEP", "1")
    command = subprocess.check_output(["bash", script], text=True).splitlines()
    target = Path(command[command.index("--target") + 1])
    assert target.parent.parent.resolve() == tmp_path.resolve()
    assert "--no-index" in command and "--ignore-installed" in command
    assert str(wheel) in command
    assert "--ep32-warm-compare" not in command and "--ep32-stages" in command
    assert command[command.index("--num-tokens") + 1:command.index("--num-max-tokens-per-rank")] == ["32", "64", "128"]
    assert plan["sampling"]["cache_steps"] == [
        "l2_read", "l2_d2d", "l2_cmo", "activation_cmo", "icache_nop_64k", "clock_wait", "target"]
    assert plan["sampling"]["cache_library"] == "/opt/cache.so"
    assert "--dispatch-only" not in command
    dispatch = subprocess.check_output(["bash", script, "--dispatch-only", "512", "32"], text=True).splitlines()
    assert "--dispatch-only" in dispatch and "--ep32-stages" in dispatch
    assert dispatch[dispatch.index("--num-tokens") + 1:dispatch.index("--num-max-tokens-per-rank")] == ["512", "32"]


@pytest.mark.parametrize("live", [0, 8192, 16384])
def test_ep32_cache_only_prefetches_live_activation(monkeypatch, live):
    import runpy
    cache = runpy.run_path(str(Path(__file__).parents[1] / "ubx" / "ep32_l2_cache.py"))
    monkeypatch.setitem(sys.modules, "torch_npu", SimpleNamespace(
        npu=SimpleNamespace(current_stream=lambda: SimpleNamespace(npu_stream=123))))
    calls = []
    obj = object.__new__(cache["AcceptanceCache"])
    obj.activation = SimpleNamespace(data_ptr=lambda: 777)
    obj.size = live
    flusher = object.__new__(cache["L2CacheFlusher"])
    flusher.source = SimpleNamespace(data_ptr=lambda: 100)
    flusher.destination = SimpleNamespace(data_ptr=lambda: 200)
    flusher.cmo = SimpleNamespace(data_ptr=lambda: 300)
    flusher.buffer_bytes, flusher.aic_count = 512, 1
    flusher._read_fn = lambda ptr, n, stream, cores: calls.append((ptr, n, stream)) or 0
    flusher._memcpy_fn = lambda d, _, s, n, k, st: calls.append((d.value, s.value, n.value, st.value)) or 0
    flusher._cmo_fn = lambda p, n, k, st: calls.append((p.value, getattr(n, "value", n), st.value)) or 0
    obj.l2 = flusher
    obj.nop = lambda: calls.append("nop")
    obj()
    assert calls == [(100, 512, 123), (200, 100, 512, 123), (300, 512, 123)] + (
        [(777, live, 123)] if live else []) + ["nop"]


def test_ep32_stages_and_clean_combine(tmp_path):
    rows = ["l2_read,200,1", "clock_wait_table,12,202", "combine_put_jit,100,216",
            "nop,32,325", "clock_wait_table,20,360", "combine_put_jit,110,382"]
    _profiler_csv(tmp_path / "kernel_details.csv", rows)
    assert st.graph_replay_perf(tmp_path, 2, "combine") == [100, 110]
    for dispatch in (True, False):
        fields = ["magic", "rdma_quiet_end" if dispatch else "quiet_end"]
        layout = dict(magic=12, fields=fields)
        records = [[[12, 510 if i < 8 else 0] for i in range(56)]]
        dst = tmp_path / "trace.json"
        st.save_ep32_stages(dst, layout, 0, records, dispatch=dispatch, expect_paired=True)
        assert json.loads(dst.read_text())["samples"] == records
        records[0][7][1] = 0
        with pytest.raises(AssertionError, match="eight paired"):
            st.save_ep32_stages(dst, layout, 0, records, dispatch=dispatch, expect_paired=True)
        records[0][0][0] = 0
        with pytest.raises(AssertionError, match="Missing per-core"):
            st.save_ep32_stages(dst, layout, 0, records, dispatch=dispatch, expect_paired=True)


def test_ep32_report_decodes_device_schemas(tmp_path):
    import re
    import runpy

    repo = Path(__file__).parents[2]
    reporter = runpy.run_path(str(repo / "tests/ubx/report_ep32_r20.py"))
    d = (repo / "deep_ep/include/deep_ep/layout/ep/diagnostics.hpp").read_text()
    c = (repo / "csrc/ubx/kernels/combine_profile_layout.h").read_text()
    def names(text):
        return re.findall(r'"(\w+)"', text.split("kNames[")[1].split("};")[0])
    native = SimpleNamespace(low_latency_reference_profile_layout=lambda: {"words": names(d)})
    layouts = {"dispatch": st.dispatch_stage_layout(native),
               "combine": dict(fields=names(c), words=128, magic=0x55425850, clock_hz=1_000_000_000)}
    for op, layout in layouts.items():
        fields = layout["fields"]
        assert len(fields) == layout["words"]
        record = [0] * layout["words"]
        record[fields.index("magic")] = layout["magic"]
        record[fields.index("kernel_entry" if op == "dispatch" else "entry")] = 1000
        record[fields.index("final_drain_end_PIPE_ALL" if op == "dispatch" else "end")] = 51000
        trace = tmp_path / f"{op}.json"
        trace.write_text(json.dumps(dict(layout=layout, rank=7, samples=[[record]] * 10)))
        rows = list(reporter["core_rows"](trace, op, 512, 5))
        assert len(rows) == 5 and rows[0]["iteration"] == 5 and rows[-1]["end_us"] == 50

    # Earlier R66 records assigned remote prefixes to local QP workers.
    layout = dict(layouts["dispatch"], joint_receive=False, local_prefix_worker=True)
    fields = layout["fields"]
    records = [[0] * layout["words"] for _ in range(56)]
    for core, rec in enumerate(records):
        rec[fields.index("magic")] = layout["magic"]
        rec[fields.index("kernel_entry")] = 1000
        rec[fields.index("final_drain_end_PIPE_ALL")] = 51000
        if core < 8:
            rec[12:15] = [22000, 24000 + core * 1000, 2]
    records[8][12:15] = [21000, 28000, 7]
    records[28][13:15] = [8, 2]
    trace = tmp_path / "parallel.json"
    trace.write_text(json.dumps(dict(layout=layout, rank=7, samples=[records])))
    csv_path = tmp_path / "parallel.csv"
    reporter["write_rows"](csv_path, list(reporter["core_rows"](trace, "dispatch", 32, 1)))
    summary, = reporter["dispatch_tails"](csv_path)
    assert summary["prefix_fanout_lanes"] == 9
    assert summary["prefix_helper_rows"] == 16 and summary["prefix_fanout_rows"] == 21
    assert summary["prefix_helper_last_us"] == 30.0
    assert summary["rx_grouped_rows"] == 8 and summary["rx_write_runs"] == 2
    assert summary["rx_output_dma_saved"] == 24

    # A single record can now carry TX stats and an actual output count.
    layout = layouts["dispatch"]
    for core, rec in enumerate(records):
        rec[12:15] = [0, 8, 3]
        rec[26] = 0
        rec[30] = 20000
        rec[37] = 9
        rec[48] = (2 << 32) | 1
        rec[49] = 256 | 3
        if core < 28 or 36 <= core < 40:
            rec[46:48] = [21000, 27000 + 100 * core]
            rec[62] = (2 << 48) | (int(core >= 36) << 32) | (1 << 16) | 2
    trace.write_text(json.dumps(dict(layout=layout, rank=7, samples=[records])))
    rows = list(reporter["core_rows"](trace, "dispatch", 64, 1))
    assert rows[0]["receive_tasks"] == 9 and not rows[0]["udma_requests"]
    assert rows[0]["prefix_loaded_us"] == 19 and not rows[0]["local_mirror_post_us"]
    reporter["write_rows"](csv_path, rows)
    summary, = reporter["dispatch_tails"](csv_path)
    assert summary["rx_cores"] == summary["rx_active"] == 56
    assert summary["rx_grouped_rows"] == 448 and summary["rx_rows"] == 504
    assert summary["rx_prefetch_batches"] == 56 and summary["rx_early_rows"] == 112
    assert summary["strided_rows"] == 64 and summary["peer_before_local_end"] == 32
    assert summary["strided_cores"] == 32 and summary["self_frame_rows"] == 4
    assert summary["fanout_prefetches"] == 64
    assert summary["strided_first_seen_us"] == 20 and summary["strided_last_issue_us"] == 29.9

    # The short forwarders, paired Count and fold workers all join output.
    for core, rec in enumerate(records):
        rec[49] = (1 << 31) | 256 | 1
        if 28 <= core < 33:
            rec[49] |= ((104 if core == 28 else 100) << 32) | (2 << 49)
        if 40 <= core < 48:
            rec[93], rec[83], rec[94] = 18000, 25000, 28000
    trace.write_text(json.dumps(dict(layout=layout, rank=7, samples=[records])))
    reporter["write_rows"](csv_path, list(reporter["core_rows"](trace, "dispatch", 64, 1)))
    summary, = reporter["dispatch_tails"](csv_path)
    assert summary["shared_frame_cores"] == 56 and summary["mixed_frame_cores"] == 0
    assert summary["frame_map_rows"] == summary["rx_rows"] == 504
    assert summary["spill_quads"] == 10 and summary["paired_count_end_us"] == 24.0
    assert summary["paired_route_seen_us"] == 17 and summary["direct_fanout_end_us"] == 27
    for rec in records:
        rec[49], rec[93], rec[83], rec[94] = 0, 0, 0, 0

    # Keep archived R53 data decodable after restoring the R52 dispatch plan.
    layout = dict(layouts["dispatch"], joint_receive=False, fields=list(layouts["dispatch"]["fields"]))
    fields = layout["fields"]
    fields[12:15] = ["remote_row_seen", "remote_row_issue", "remote_row_work"]
    records = [[0] * layout["words"] for _ in range(56)]
    for core, rec in enumerate(records):
        rec[fields.index("magic")] = layout["magic"]
        rec[fields.index("kernel_entry")] = 1000
        rec[fields.index("final_drain_end_PIPE_ALL")] = 51000
        if core < 8:
            rec[fields.index("rdma_wqes")] = 1
    for core, first, seen, issue in ((53, 20, 22000, 24500), (13, 23, 26000, 28500)):
        records[core][12:15] = [seen, issue, first | (1 << 8) | (2 << 12) | (4 << 18) | (1 << 24)]
    trace = tmp_path / "rows.json"
    trace.write_text(json.dumps(dict(layout=layout, rank=7, samples=[records])))
    rows = list(reporter["core_rows"](trace, "dispatch", 32, 1))
    assert rows[53]["remote_first_token"] == 20 and rows[53]["remote_self"] == 1
    assert rows[53]["remote_fm"] == 2 and rows[53]["remote_clos"] == 4
    csv_path = tmp_path / "lanes.csv"
    reporter["write_rows"](csv_path, rows)
    summary, = reporter["dispatch_tails"](csv_path)
    assert summary["active_qps"] == 8 and summary["remote_lanes"] == summary["remote_tokens"] == 2
    assert summary["remote_early_lanes"] == 1 and summary["remote_row_last_issue_us"] == 27.5

    layout = st.ep32_combine_stage_layout(layouts["combine"])
    assert layout.pop("wire_reference") and layout["single_returns"]
    assert layout.pop("tail_roce")
    layout["auto_roce"] = True  # archived queue-credit-only traces
    layout.update(relay_pair_waves=True, prime_qps=8)
    layout["single_returns"] = True  # R51 and older single-row traces
    fields = layout["fields"]
    records = [[0] * 128 for _ in range(56)]
    def put(i, **values):
        for key, number in values.items():
            records[i][fields.index(key)] = number
    for i in range(56):
        put(i, entry=1000, end=30000 + i, role=0 if i < 32 else 4, magic=layout["magic"], bs=512)
    # Retain coverage of signed int64 words in archived aggregated traces.
    raw_post = 1250 | (448 << 17) | (200 << 27) | (25 << 40) | (75 << 51) | (2 << 62)
    previous, = reporter["decode_posts"](
        dict.fromkeys(reporter["RETURN_SLOTS"], 0) | dict(init_done=3000, helper_begin=raw_post - (1 << 64)),
        1000, 1000, 512, 7, 0, 19)
    assert previous["rows"] == 2 and previous["payload_bytes"] == 14336
    # One compressed write followed by one full BF16 row with its footer.
    packed = 1000 | (192 << 17) | (125 << 27) | (10 << 40) | (35 << 51) | (1 << 62)
    raw = 1250 | (272 << 17) | (100 << 27) | (25 << 40) | (75 << 51) | (1 << 62)
    put(19, init_done=3000, helper_begin=packed, helper_end=raw, push_end=0x32,
        expert_read_bytes=(1 << 48) | (2 << 32) | (2 << 16) | 4,
        scatter_read_end_or_prefix_steps=(6 << 48) | (5 << 32) | (4 << 16) | 3)
    put(19, merged_returns=1 | (9 << 16) | (11 << 32) | (7 << 48), first_relay_frame=5500,
        packed_members=5 | (8 << 16) | (3 << 32) | (2 << 48),
        raw_members=(4 | (6 << 16) | (12 << 32) | (3 << 48) | (1 << 63)) - (1 << 64),
        local_mte_bytes=8192 | (4 << 32) | (1 << 48),
        rdma_packets=2, packed_returns=1, raw_returns=1,
        helper_rows=2, push_begin=14848, partial_send_first=19000, partial_send_last=23000,
        route_arrive=2500, total_rows=1, partial_tokens=1, local_rows=6144, encoder_rows=6144,
        half_sent0=13500, first_wqe=19000, last_wqe=23000, udma_issue_ticks=1200)
    # Same scatter core can run a local relay and produce final output.
    wire = dict(layout, wire_reference=True, relay_pair_waves=False)
    original = [record.copy() for record in records]
    records[19][fields.index("same_host_peer_mte_bytes")] = 6144
    records[19][fields.index("local_mte_bytes")] = 1
    put(19, member_ready_first=24000, member_ready_last=29000,
        route_wait_ticks=(1 << 32) | (5 << 16) | 7)
    put(32, role=4, members_pushed=8, packed_members=6, raw_members=2, partial_tokens=1,
        same_host_peer_mte_bytes=8704, final_tokens=1, output_done=28000)
    sample_path = tmp_path / "wire.json"
    st.save_ep32_stages(sample_path, wire, 7, [records], dispatch=False, expect_paired=True)
    wire_posts = []
    wire_cores = list(reporter["core_rows"](sample_path, "combine", 512, 1, wire_posts))
    assert len(wire_posts) == 2 and wire_cores[19]["return_runs_1"] == 2
    assert wire_cores[19]["half_payload_bytes"] == 6144
    assert wire_cores[32]["member_rows"] == 8 and wire_cores[32]["half_payload_bytes"] == 8704
    assert wire_cores[32]["output_done_us"] == 27
    wire_csv = tmp_path / "wire.csv"
    reporter["write_rows"](wire_csv, wire_cores)
    framed, = reporter["combine_tails"](wire_csv)
    assert framed["fused_pairs"] == 7 and framed["single_inputs"] == 5
    assert framed["posts_after_prefetch"] == 1
    assert framed["local_half_begin_us"] == 23 and framed["local_half_end_us"] == 28
    assert framed["half_payload_bytes"] == 14848 and framed["half_single"] == 1
    assert framed["partial_tokens"] == 2 and framed["partial_spills"] == 1
    assert framed["single_posts"] == 2 and framed["pair_posts"] == 0
    records = original
    put(33, half_sent0=27, half_sent1=23, half_sent6=3, raw_returns=3, udma_batches=3, udma_quiets=1,
        expert_read_bytes=32768,
        udma_last_submit=9000, source_begin=11000, output_done=24000, final_tokens=4,
        udma_quiet_begin=25000, udma_quiet_end=28000, udma_quiet_ticks=3000)
    put(18, role=4, members_pushed=8, push_end=15500)
    put(40, rdma_packets=(8704 << 32) + (1 << 16) + 1, partial_send_first=6000, partial_send_last=7900,
        udma_batches=2, udma_quiets=1, udma_quiet_begin=15000, udma_quiet_end=20000, udma_quiet_ticks=5000,
        source_begin=22000, output_done=26000, final_tokens=3)
    put(41, helper_begin=4000, helper_end=18000, helper_rows=25)
    put(48, route_post=(8192 << 32) | 1, cross_host_rdma_bytes=(8192 << 32) | 65536,
        first_wqe=12, last_wqe=(21 << 32) | 13, half_sent0=21200, half_sent1=26000)
    p = tmp_path / "overlap.json"
    st.save_ep32_stages(p, layout, 7, [records], dispatch=False, expect_paired=True)
    posts = []
    cores = list(reporter["core_rows"](p, "combine", 512, 1, posts))
    first, post = posts
    assert first["rows"] == post["rows"] == 1 and first["wave"] == 1
    assert first["payload_bytes"] == 6144 and first["post_us"] == 18
    assert post["post_us"] == 22 and post["codec_stall_us"] == 0.4 and post["payload_bytes"] == 8704
    assert post["wave"] == 2
    assert cores[19]["return_input_prefetches"] == 1 and cores[19]["merged_returns"] == 0
    gather = cores[19]
    assert gather["first_relay_frame_us"] == 4.5 and gather["quiet_begin_us"] == ""
    assert gather["relay_pair_waves"] == 0x80 and gather["relay_pair_batches"] == 1
    # Receiver rank 15 gets data from relay rank 7 on the same core.
    paired = dict(post, rank=15, wave=7, rows=2)
    split = [dict(paired, rows=1), dict(paired, rows=1, post_us=25)]
    other = dict(post, rank=15, wave=6)
    reporter["match_relay_pairs"]([paired, *split, other], cores)
    assert paired["from_relay_pair"] == 1 and other["from_relay_pair"] == 0
    merged, = reporter["supply_report"]([paired, other])
    divided, = reporter["supply_report"](split)
    assert (merged["relay_pairs_merged"], merged["relay_pairs_split"]) == (1, 0)
    assert (divided["relay_pairs_merged"], divided["relay_pairs_split"]) == (0, 1)
    assert (gather["w0_relay_member_misses"], gather["w0_owner_member_misses"], gather["w0_half_misses"]) == (9, 11, 7)
    assert (gather["prefix_consumed"], gather["remote_prefix_reads"]) == (5, 2)
    assert (gather["lookahead_windows"], gather["lookahead_hits"]) == (8, 3)
    assert (gather["frame_consumed"], gather["ordered_dense_reads"], gather["relay_frame_rows"]) == (4, 12, 3)
    assert (gather["witness_sent"], gather["witness_received"], gather["witness_escapes"]) == (4, 6, 1)
    assert gather["local_mte_bytes"] == 8192
    assert cores[40]["solo_rows"] == 1 and cores[40]["solo_first_us"] == 5
    assert cores[40]["solo_last_us"] == 6.9 and cores[40]["streamed_first_us"] == ""
    assert cores[19]["helper_begin_us"] == "" and cores[19]["fm_bytes"] == 0
    # A 2 us hole on one QP is fully covered by a second QP. Removing it
    # leaves a 1 us supply gap at 25 GB/s after the first 25,000 B drain.
    run = dict(post, payload_bytes=25000)
    third = dict(run, seq=1, post_us=24)
    filled, = reporter["supply_report"]([run, third, dict(run, qp=2, post_us=22.5)])
    gap, = reporter["supply_report"]([run, third])
    assert filled["model_idle_us"] == 0 and gap["model_idle_us"] == 1
    # The gap before the post that crosses 25% belongs to the first quarter.
    early, = reporter["supply_report"]([run, third, *[dict(run, post_us=t) for t in (26, 27, 28, 29, 30, 31)]])
    assert early["model_idle_to_rows25_us"] == early["model_idle_after_rows25_us"] == 1
    assert gap["model_idle_to_rows25_us"] == 0 and gap["model_idle_after_rows25_us"] == 1
    assert filled["first_qp_span_us"] == 0.5 and filled["last_qp_span_us"] == 1.5
    assert filled["all_active_started_us"] == 22.5 and gap["first_qp_span_us"] == gap["last_qp_span_us"] == 0
    assert [filled[f"payload{q}_post_us"] for q in (25, 50, 75)] == [22, 22.5, 24]
    uneven, = reporter["supply_report"]([dict(run, payload_bytes=75000), third])
    assert uneven["payload75_post_us"] == 22
    assert gap["max_card_post_gap_us"] == 2 and gap["active_qps"] == 1
    assert cores[19]["half_packed"] == cores[19]["raw_returns"] == 1
    assert cores[19]["return_runs_1"] == 2 and cores[19]["roce_submit_ticks_us"] == 1.2
    assert cores[48]["half_payload_bytes"] == 8192 and cores[48]["cross_host_rdma_bytes"] == 0
    assert cores[48]["prefix_consumed"] == 12 and cores[48]["frame_consumed"] == 13
    assert cores[48]["half_sent0_us"] == 20.2 and cores[48]["half_sent1_us"] == 25
    path = tmp_path / "cores.csv"
    reporter["write_rows"](path, cores)
    tail, = reporter["combine_tails"](path)
    assert tail["active_qps"] == tail["return_qps"] == 1
    assert (tail["final_workers"], tail["final_rows"], tail["max_final_tokens"]) == (2, 7, 4)
    assert tail["end_after_output_us"] == float(tail["end_us"]) - tail["output_done_us"]
    assert tail["solo_rows"] == 1 and tail["solo_payload_bytes"] == 8704 and tail["solo_sqs"] == 1
    assert tail["return_input_prefetches"] == 1
    assert tail["combined_first_us"] == 5 and tail["combined_last_us"] == 22
    assert tail["combined_payload_bytes"] == 8704 + 14848
    assert tail["return_wqes"] == 3 and cores[40]["cross_host_rdma_bytes"] == 8704
    assert tail["borrowed_senders"] == 1 and tail["borrowed_rows"] == 8 and tail["gather_cores"] == 31
    assert tail["borrowed_end_us"] == 14.5
    assert cores[19]["expert_read_bytes"] == 0 and cores[33]["expert_read_bytes"] == 32768
    assert (tail["mixed_owners"], tail["paired_halves"], tail["resumed_owners"], tail["held_complete"]) == (4, 2, 2, 1)
    assert tail["last_return_us"] == 22 and tail["return_bytes"] == 14848
    assert tail["scatter_active_sqs"] == tail["scatter_drains"] == 1
    assert tail["scatter_last_so_us"] == 8 and tail["scatter_first_final_us"] == 10
    assert tail["scatter_tokens_before_quiet"] == 4 and tail["scatter_quiet_max_us"] == 3
    assert tail["scatter_early_drains"] == 0
    assert tail["half_tokens_before_quiet"] == 0 and tail["half_last_quiet_us"] == 19
    assert tail["remote_helper_candidates"] == 27 and tail["remote_helper_packed"] == 23
    assert tail["remote_helper_late"] == tail["member_helper_late_rows"] == 3
    assert cores[48]["ordered_dense_reads"] == 21 and tail["ordered_dense_reads"] == 21 + 12
    assert tail["framed_reads"] == 13 + 4 and tail["prefix_reads"] == 12 + 5
    assert tail["first_relay_frame_us"] == 4.5
    assert tail["relay_pair_batches"] == 1 and tail["relay_frame_rows"] == 3
    assert (tail["w0_relay_member_misses"], tail["w0_owner_member_misses"], tail["w0_half_misses"]) == (9, 11, 7)
    assert (tail["witness_sent"], tail["witness_received"], tail["witness_escapes"]) == (4, 6, 1)
    assert cores[19]["incremental_steps"] == 3
    assert (tail["owner_prefetches"], tail["relay_prefetches"], tail["prefetch_ready"]) == (4, 5, 6)
    assert tail["member_helper_packed_rows"] == 25 and tail["last_member_helper_us"] == 17
    cores[33].update(udma_quiet_begin_us=14, udma_quiet_end_us=17)
    reporter["write_rows"](path, cores)
    early, = reporter["combine_tails"](path)
    assert early["scatter_early_drains"] == early["scatter_drains"] == 1
    assert early["scatter_tokens_before_quiet"] == 0
    assert tail["explicit_roce_quiets"] == 0 and tail["last_quiet_us"] == ""
    layout.pop("single_returns")
    layout["ready_pairs"] = True
    # One single row, then two packed rows with one common trailer.
    pair = 1250 | (384 << 17) | (220 << 27) | (25 << 40) | (75 << 51) | (2 << 62)
    put(19, helper_end=pair - (1 << 64), merged_returns=0, helper_rows=65537, push_begin=18432,
        raw_returns=0, packed_returns=3)
    st.save_ep32_stages(p, layout, 7, [records], dispatch=False, expect_paired=True)
    posts = []
    cores = list(reporter["core_rows"](p, "combine", 512, 1, posts))
    reporter["write_rows"](path, cores)
    paired, = reporter["combine_tails"](path)
    assert paired["single_posts"] == paired["pair_posts"] == 1
    assert paired["owner_rows"] == 3 and paired["return_wqes"] == 3  # includes one solo
    supply, = reporter["supply_report"](posts)
    assert supply["runs"] == 2 and supply["rows"] == 3 and supply["payload_bytes"] == 18432
    assert [supply[f"rows{q}_post_us"] for q in (25, 50, 75)] == [18, 22, 22]
    # R46 primes QPs 0..7, but QP 19 can post two rows on its first WRITE.
    put(19, helper_begin=pair - (1 << 64), helper_end=0, push_end=1, helper_rows=65536,
        rdma_packets=1, packed_returns=2, push_begin=12288)
    st.save_ep32_stages(p, layout, 7, [records], dispatch=False, expect_paired=True)
    posts = []
    list(reporter["core_rows"](p, "combine", 512, 1, posts))
    assert len(posts) == 1 and posts[0]["wave"] == 0 and posts[0]["rows"] == 2
    for batch, prime in [(32, 8), (512, 32)]:
        st.save_ep32_stages(p, dict(layout, prime_qps=prime), 7, [records], dispatch=False, expect_paired=True)
        with pytest.raises(ValueError, match="ready pair counts"):
            list(reporter["core_rows"](p, "combine", batch, 1, []))
    put(19, quiet_end=28000)
    with pytest.raises(AssertionError, match="Unexpected explicit RoCE Quiet"):
        st.save_ep32_stages(p, layout, 7, [records], dispatch=False, expect_paired=True)
    put(19, quiet_end=0, partial_send_last=0)
    with pytest.raises(AssertionError, match="Missing RoCE post"):
        st.save_ep32_stages(p, layout, 7, [records], dispatch=False, expect_paired=True)


def test_ep32_dc_and_short_stripes(tmp_path):
    import runpy
    report = runpy.run_path(str(Path(__file__).parents[1] / "ubx/report_ep32_r20.py"))
    def times(n):
        return dict(ranks=[dict(kernel_us=([900] * 5 + [n + i] * 5)) for i in range(32)])
    total, = report["dc_totals"]([dict(config=dict(B=32), dispatch=times(12), combine=times(28))])
    assert total["dc_us"] == 71 and total["slowest_rank_sum_us"] == 102
    schema = dict(fields=["magic", "rdma_quiet_end", "rdma_wqes"], magic=9, direct_stripes=True)
    for n in (1, 4, 8):
        records = [[9, 250, 2] if i < n else [9, 0, 0] for i in range(56)]
        st.save_ep32_stages(tmp_path / "d.json", schema, 0, [records], dispatch=True, expect_paired=True)
        records[0][1] = 0
        with pytest.raises(AssertionError, match="send/Quiet"):
            st.save_ep32_stages(tmp_path / "d.json", schema, 0, [records], dispatch=True, expect_paired=True)

    for dispatch in (True, False):
        new = dict(magic=9, tail_roce=True, fields=["magic", "rdma_quiet_end", "rdma_wqes", "rdma_quiet_begin"]
                   if dispatch else ["magic", "quiet_end", "rdma_packets", "partial_send_last", "role"])
        for split in (True, False):
            active = set(range(8)) | ({15} if split else set())
            records = [[9, 250, 1 + int(not split and i == 0), 220, 0] if i in active else [9, 0, 0, 0, 0]
                       for i in range(56)]
            st.save_ep32_stages(tmp_path / "tail.json", new, 0, [records], dispatch=dispatch, expect_paired=True)
            records[max(active)][1] = 0
            with pytest.raises(AssertionError, match="send/Quiet"):
                st.save_ep32_stages(tmp_path / "tail.json", new, 0, [records], dispatch=dispatch, expect_paired=True)

    schema["auto_roce"] = True
    for n in (1, 8):
        records = [[9, 0, 2 if i < n else 0] for i in range(56)]
        st.save_ep32_stages(tmp_path / "nbi.json", schema, 0, [records], dispatch=True, expect_paired=True)
        records[n - 1][1] = 250
        with pytest.raises(AssertionError, match="Unexpected explicit RoCE Quiet"):
            st.save_ep32_stages(tmp_path / "nbi.json", schema, 0, [records], dispatch=True, expect_paired=True)


@pytest.mark.parametrize("bs,expected", [(1, 32), (32, 1023), (512, 16358)])
def test_ep32_r43_return_bank_dependencies(bs, expected):
    # A replay can reuse its parity bank only after the destination
    # finished the previous use. Prove the reverse edge for these routes
    # from actual data dependencies, independently of clock alignment.
    routes = st.make_routes(32, bs, 8, 640, 0)
    deps = [set() for _ in routes]
    writes = []
    for dst, tokens in enumerate(routes):
        for experts in tokens:
            ranks = [expert // 20 for expert in experts]
            deps[dst].update(ranks)
            remote = [rank for rank in ranks if rank // 16 != dst // 16]
            if not remote:
                continue
            src = remote[0] if bs >= 256 and len(remote) == 1 else dst ^ 16
            writes.append((src, dst))
            deps[dst].add(src)
    assert len(writes) == expected
    # Dispatch also waits for its peer, including on a short stripe.
    assert all((rank ^ 16) in need for rank, need in enumerate(deps))
    assert all(dst in deps[src] for src, dst in writes)
    if bs == 512:
        assert sum(dst ^ 16 != src for src, dst in writes) <= 270
        assert all(len(need) == 32 for need in deps)


def test_ep32_independent_checks_keep_runtime_errors_fatal(monkeypatch):
    args = SimpleNamespace(group_backend="tcpstore")
    monkeypatch.setattr(st, "host_gather", lambda *a: [None, "AssertionError: bad fold"])
    with pytest.raises(st.AccuracyFailure, match="bad fold"):
        st.agree_check(lambda: None, args, 0, accuracy=True)
    monkeypatch.setattr(st, "host_gather", lambda *a: [None, "RuntimeError: device failed"])
    with pytest.raises(AssertionError, match="device failed") as failure:
        st.agree_check(lambda: None, args, 0, accuracy=True)
    assert not isinstance(failure.value, st.AccuracyFailure)


@pytest.mark.parametrize("n,rank", [(1, 0), (32, 15), (64, 24)])
def test_ep32_isolated_combine_never_repairs_dispatch(n, rank):
    torch = pytest.importorskip("torch")
    args = SimpleNamespace(num_experts=640, num_topk=8, num_tokens=n, hidden=256, smooth="shared",
                           backend="rdma", ep32_stages=True, do_cpu_sync=False,
                           group_backend="tcpstore", control_group=SimpleNamespace(rank=lambda: rank))
    routes = st.make_routes(32, n, 8, 640, 0, "normal")
    for src in range(32):
        routes[src][0][3] = -1
    entries = st.expert_entries(routes, 640, 32, rank)
    original = SimpleNamespace(num_max_tokens_per_rank=n, num_expanded_tokens=32*n*8, num_recv_tokens=32*n,
                               expert_recv_counts=None, num_unaligned_recv_tokens_per_expert=None,
                               psum_num_recv_tokens_per_expert=None, num_recv_tokens_per_expert_list=[],
                               smooth_int8=True, relay_read_index=torch.tensor([-11], dtype=torch.int32))
    recv, h = st.ep32_isolated_inputs(original, routes, entries, args, rank, "cpu")
    assert h is not original and original.relay_read_index.tolist() == [-11]
    st.verify_dispatch(recv, h, entries, args, 32, n, routes)
    assert h.send_counts.tolist() == st.expected_send_counts(entries, 32)
    st.verify_ep32_folds(h.relay_read_index.flatten().tolist(), n, rank, routes, 640)
    assert [row["length"] for row in st.ep32_fold_snapshot(h, rank)] == [n]*4


def test_ep32_partial_report_separates_isolated_combine(tmp_path, monkeypatch):
    import runpy
    report = runpy.run_path(str(Path(__file__).parents[1] / "ubx/report_ep32_r20.py"))["report"]
    for name in ("core_rows", "combine_tails"):
        monkeypatch.setitem(report.__globals__, name, lambda *args: [{"sample": 1}])
    monkeypatch.setitem(report.__globals__, "dispatch_tails", lambda path: [
        dict(bs=32, local_route_bytes=2048, stripe_ticket_bytes=0, pair_count_bytes=0, rdma_phase0_post_us=""),
        dict(bs=512, local_route_bytes=0, stripe_ticket_bytes=32, pair_count_bytes=1280, rdma_phase0_post_us=7),
    ])

    results = []
    for i, (bs, failed) in enumerate(((1, "dispatch"), (32, "combine"), (512, None))):
        result = dict(case_id=i, route="normal", config={"B": bs}, operator_status={},
                      correctness="failed" if failed else "passed", errors={failed: "mismatch"} if failed else {},
                      combine_input="isolated" if failed == "dispatch" else "dispatch")
        for op in ("dispatch", "combine"):
            result["operator_status"][op] = "failed" if op == failed else "passed"
            if op == failed:
                continue
            result[op] = result[op + "_stages"] = {"ranks": [{"kernel_us": [999] * 5 + [bs] * 5}] * 32}
            for rank in range(32):
                base = tmp_path / f"case_{i:05d}" / "normal/clock_graph" / op / f"rank_{rank:03d}"
                (base / "stages").mkdir(parents=True)
                for directory in (base, base / "stages"):
                    (directory / "cache.json").write_text("{}")
        results.append(result)

    (tmp_path / "summary.json").write_text(json.dumps(dict(status="partial", world_size=32, results=results)))
    report(tmp_path)
    with (tmp_path / "r20_summary.csv").open() as f:
        assert {(int(r["bs"]), r["operation"], r["input_source"], float(r["mean_us"]))
                for r in csv.DictReader(f) if r["mode"] == "clean"} == {
            (1, "combine", "isolated", 1), (32, "dispatch", "activation", 32),
            (512, "dispatch", "activation", 512), (512, "combine", "dispatch", 512)}
    with (tmp_path / "dispatch_boundary.csv").open() as f:
        assert [(r["bs"], r["observed_path"]) for r in csv.DictReader(f)] == [("32", "UBMem"), ("512", "URMA")]
    with (tmp_path / "dc_total.csv").open() as f:
        assert [r["bs"] for r in csv.DictReader(f)] == ["512"]
    with (tmp_path / "admission.csv").open() as f:
        assert sum(r["status"] == "failed" for r in csv.DictReader(f)) == 2


def test_ep32_jit_headers_reject_an_old_wheel(tmp_path):
    package = tmp_path / "pkg/deep_ep"
    package.mkdir(parents=True)
    (package / "include").symlink_to(st.PROJECT_ROOT / "deep_ep/include")
    shutil.copytree(st.PROJECT_ROOT / "csrc", package / "_kernel_src/csrc",
                    ignore=shutil.ignore_patterns("*.cpp", "*.o", "*.so"))
    hashes = st.ep32_package_identity(package)
    assert "deep_ep/include/deep_ep/impls/ep/dispatch.hpp" in hashes
    assert "deep_ep/include/deep_ep/comm/device_profile.hpp" in hashes
    (package / "_kernel_src/csrc/ubx/kernels/combine_ep32.h").write_text("older kernel")
    with pytest.raises(RuntimeError, match="combine_ep32.h"):
        st.ep32_package_identity(package)
