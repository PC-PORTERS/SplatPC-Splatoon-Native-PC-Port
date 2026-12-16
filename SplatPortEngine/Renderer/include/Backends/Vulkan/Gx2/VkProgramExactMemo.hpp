#pragma once

#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct ProgMruEntry {
    uint64_t Key{0};
    Program* Prog{nullptr};
    bool Valid{false};
};

struct ExactKeyMemoEntry {
    const uint8_t* Mem{nullptr};
    uint32_t VsAddr{0};
    uint32_t VsSize{0};
    uint32_t PsAddr{0};
    uint32_t PsSize{0};
    uint32_t Rect{0};
    uint32_t Points{0};
    uint32_t CurVsAttribs{0};
    uint64_t FetchRev{0};
    bool ReadsValid{false};
    uint32_t VsParamMask{0};
    uint32_t PsTexMask{0};
    uint32_t VsTexMask{0};
    std::array<uint32_t, Renderer::Gx2::ExactKeyRegisterCount> Words{};
    std::array<uint32_t, 36> TexBits{};
    std::vector<uint8_t> VsBytes;
    std::vector<uint8_t> PsBytes;
    uint64_t VsWritten{Renderer::Gx2::WriteUntracked}, PsWritten{Renderer::Gx2::WriteUntracked}, WatchBatch{0},
        VerifiedEpoch{0};
    uint64_t ShaderStamp{0}, VsWriteGen{0}, PsWriteGen{0}, ExactKey{0};
    uint8_t StableEpochs{0};
    bool Valid{false};
};

inline bool ExactMemoRegistersMatch(const ExactKeyMemoEntry& M, const RenderState& S) {
    const uint32_t PsInputs = std::min<uint32_t>(S.Regs[0xA1B3u] & 0x3Fu, 32u);
    constexpr unsigned PsInputWord = Renderer::Gx2::ExactWordIndex(0xA191u);
    constexpr unsigned VsParamFirst = Renderer::Gx2::ExactWordIndex(0xA185u);
    constexpr unsigned VsParamLast = Renderer::Gx2::ExactWordIndex(0xA18Eu);

    for (unsigned I = 0u; I < Renderer::Gx2::ExactKeyRegisterCount; ++I) {
        if (I >= VsParamFirst && I <= VsParamLast) {
            const unsigned K = I - VsParamFirst;
            if (M.ReadsValid && (K >= 8u || ((M.VsParamMask >> (K * 4u)) & 0xFu) == 0u)) continue;
        }
        const uint32_t W =
            (I >= PsInputWord + PsInputs && I < PsInputWord + 32u) ? 0u : S.Regs[Renderer::Gx2::ExactKeyRegisters[I]];
        if (W != M.Words[I]) return false;
    }

    for (unsigned Stage = 0u; Stage < 2u; ++Stage) {
        const unsigned Base = Renderer::Gx2::TranslatorTextureBases[Stage];
        const uint32_t Mask = Stage == 0u ? M.PsTexMask : M.VsTexMask;
        for (unsigned Slot = 0u; Slot < 18u; ++Slot) {
            if (M.ReadsValid && ((Mask >> Slot) & 1u) == 0u) continue;
            const uint32_t Bits = (S.Regs[Base + Slot * 7u] & 7u) | (((S.Regs[Base + Slot * 7u + 4u] >> 8) & 3u) << 3);
            if (Bits != M.TexBits[Stage * 18u + Slot]) return false;
        }
    }
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
