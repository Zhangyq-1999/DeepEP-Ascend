// Copyright (c) 2026, Lu Lu
#pragma once
#include <kernel_operator.h>
#include <shmem.h>
#include <ubx/kernels/combine_server_dedup_kernel.h>
#include <ubx/kernels/combine_ep32.h>
#include <ubx/kernels/dispatch_server_dedup_magic.h>
#include <ubx/kernels/ep_memory_server_dedup_combine_tiling.h>

template <uint32_t Group, uint32_t Hidden, uint32_t TopK, uint32_t Experts, uint32_t UbBytes,
          bool WholeTable, bool RemoteFirst, bool Profile = false>
__aicore__ inline void CombinePut(
    GM_ADDR comm, GM_ADDR expert, GM_ADDR destination, GM_ADDR counts, GM_ADDR weights, GM_ADDR types, GM_ADDR relay,
    GM_ADDR mask, GM_ADDR output, GM_ADDR tiling, uint32_t rowLimit, GM_ADDR profile, GM_ADDR sourceIds)
{
    const auto* args = reinterpret_cast<const __gm__ UbxDispatch::CommArgs*>(comm);
    util_set_ffts_config(args->fftsVal);
    uint32_t magic;
    {
        AscendC::TPipe pipe;
        magic = UbxDispatch::RotateDispatchServerDedupMagic(args, AscendC::GetBlockIdx(), &pipe);
    }
    const auto* td = reinterpret_cast<const volatile __gm__ UbxCombine::EpServerDedupCombineTilingData*>(tiling);
    UbxCombine::StageProfile<Profile> profiler;
    profiler.Init(profile, args->rank, args->rankSize, td->bs);
#ifdef DEEPEP_EP32_FOLDED
    UbxCombine::Ep32::PairedReduce<Experts, Profile, UbBytes> paired;
    paired.Run(args, expert, destination, counts, weights, sourceIds, output, td->bs, rowLimit,
               magic, &profiler, relay, td->numMaxTokensPerRank);
#else
    if (td->tilingKey != Group || !UbxDispatch::LlTilingKeyValid(args->rankSize, td->tilingKey)) {
        AscendC::Trap();
        return;
    }
    if constexpr (Group == 8U && Hidden == UbxCombine::Ep32::WaveCodec::Row::elements &&
                  Hidden % 32U == 0U && TopK == 8U && UbBytes >= 160U * 1024U) {
        if (args->rankSize == 32 && args->reserved0 == 16 && sourceIds != nullptr &&
            td->dtype == UbxDispatch::DISPATCH_DEDUP_DATA_TYPE_BFP16 && td->numMaxTokensPerRank <= 512U &&
            AscendC::GetBlockNum() > 32U) {
            UbxCombine::Ep32::PairedReduce<Experts, Profile, UbBytes> paired;
            paired.Run(args, expert, destination, counts, weights, sourceIds, output, td->bs, rowLimit, magic, &profiler, relay, td->numMaxTokensPerRank);
            profiler.Mark(UbxCombineProfile::end);
            profiler.Save();
            return;
        }
    }
    const bool dedup = deep_ep::EpServerDedupEnabled(td->numMaxTokensPerRank, args->rankSize, true);
    UbxCombine::CombineMemoryServerDedupKernel<Group, UbBytes, WholeTable, RemoteFirst, Profile> kernel;
    kernel.Init(comm, expert, destination, counts, weights, types, relay, mask, output,
                td->bs, td->numMaxTokensPerRank, Hidden, TopK, Experts, td->dtype, magic, dedup, rowLimit, &profiler);
    kernel.Process();
#endif
    profiler.Mark(UbxCombineProfile::end);
    profiler.Save();
}
