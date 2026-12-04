#pragma once

#include "Gx2/ShaderKey.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <array>
#include <bit>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct FastResolveKey {
    const uint8_t* Mem{nullptr};
    uint32_t VsAddr{0};
    uint32_t VsSize{0};
    uint32_t PsAddr{0};
    uint32_t PsSize{0};
    uint32_t Rect{0};
    uint32_t Points{0};
    uint32_t CurVsAttribs{0};
    uint64_t FetchRev{0};
    uint64_t TranslatorRegGen{0};
    uint64_t TranslatorTexGen{0};
    uint64_t Epoch{0};
    uint64_t ShaderStamp{0};
    uint32_t PsTexMask{0};
    uint32_t VsTexMask{0};
    bool TexReadsValid{false};
    std::array<uint8_t, 36> MaskedTexBits{};
    Program* Prog{nullptr};
    bool Valid{false};
};

inline uint32_t ProgramMemoStateSig(const RenderState& S) {
    return S.Regs[0xA200u] ^ (S.Regs[0xA202u] * 0x9E3779B1u) ^ (S.Regs[0xA104u] << 7) ^
           ((S.Regs[0xA1B3u] & 0x3Fu) << 13);
}

inline size_t ProgramMemoSetIndex(uint32_t VsAddr, uint32_t PsAddr, uint32_t Attribs, uint32_t Rect, uint32_t Points,
                                  uint32_t Sig, size_t NumSets) {
    uint32_t H = VsAddr * 2654435761u ^ PsAddr * 2246822519u ^ (Sig * 0x85EBCA6Bu) ^ (Attribs << 7) ^ (Rect << 11) ^
                 (Points << 13);
    H ^= H >> 16;
    return size_t(H) & (NumSets - 1u);
}

inline size_t FastResolveSlotIndex(uint32_t VsAddr, uint32_t PsAddr, uint32_t Rect, uint32_t Points, uint32_t RegSig,
                                   size_t TableSize) {
    const uint32_t H =
        (VsAddr >> 4) ^ ((PsAddr >> 4) * 0x9E3779B1u) ^ (RegSig * 0x85EBCA6Bu) ^ (Rect << 4) ^ (Points << 5);
    return size_t((H ^ (H >> 16)) & (TableSize - 1u));
}

inline Program* TryFastResolveLookup(FastResolveKey& Fast, const RenderState& S, const uint8_t* Mem, uint32_t VsAddr,
                                     uint32_t VsSize, uint32_t PsAddr, uint32_t PsSize, uint64_t FetchRev,
                                     uint32_t Rect, uint32_t Points, uint64_t Epoch, uint64_t Stamp) {
    if (!Fast.Valid || Fast.Mem != Mem || Fast.VsAddr != VsAddr || Fast.VsSize != VsSize || Fast.PsAddr != PsAddr ||
        Fast.PsSize != PsSize || Fast.Rect != Rect || Fast.Points != Points || Fast.CurVsAttribs != S.CurVsAttribs ||
        Fast.FetchRev != FetchRev || Fast.TranslatorRegGen != S.TranslatorRegGen || Fast.Epoch != Epoch ||
        Fast.ShaderStamp != Stamp) {
        return nullptr;
    }
    if (Fast.TranslatorTexGen != S.TranslatorTexGen) {
        if (!Fast.TexReadsValid) return nullptr;
        for (uint32_t M = Fast.PsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            const unsigned Base = TranslatorTextureBases[0] + Slot * 7u;
            const uint8_t Bits = uint8_t((S.Regs[Base] & 7u) | (((S.Regs[Base + 4u] >> 8) & 3u) << 3));
            if (Bits != Fast.MaskedTexBits[Slot]) return nullptr;
        }
        for (uint32_t M = Fast.VsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            const unsigned Base = TranslatorTextureBases[1] + Slot * 7u;
            const uint8_t Bits = uint8_t((S.Regs[Base] & 7u) | (((S.Regs[Base + 4u] >> 8) & 3u) << 3));
            if (Bits != Fast.MaskedTexBits[18u + Slot]) return nullptr;
        }
        Fast.TranslatorTexGen = S.TranslatorTexGen;
    }
    return Fast.Prog;
}

inline void StoreFastResolveKey(FastResolveKey& Fast, const RenderState& S, const uint8_t* Mem, uint32_t VsAddr,
                                uint32_t VsSize, uint32_t PsAddr, uint32_t PsSize, uint64_t FetchRev, uint32_t Rect,
                                uint32_t Points, uint64_t Epoch, uint64_t Stamp, bool ReadsValid, uint32_t PsTexMask,
                                uint32_t VsTexMask, const uint32_t* TexBits, Program* Prog) {
    Fast.Mem = Mem;
    Fast.VsAddr = VsAddr;
    Fast.VsSize = VsSize;
    Fast.PsAddr = PsAddr;
    Fast.PsSize = PsSize;
    Fast.Rect = Rect;
    Fast.Points = Points;
    Fast.CurVsAttribs = S.CurVsAttribs;
    Fast.FetchRev = FetchRev;
    Fast.TranslatorRegGen = S.TranslatorRegGen;
    Fast.TranslatorTexGen = S.TranslatorTexGen;
    Fast.Epoch = Epoch;
    Fast.ShaderStamp = Stamp;
    Fast.PsTexMask = PsTexMask;
    Fast.VsTexMask = VsTexMask;
    Fast.TexReadsValid = ReadsValid;
    if (ReadsValid) {
        for (uint32_t M = PsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            Fast.MaskedTexBits[Slot] = uint8_t(TexBits[Slot]);
        }
        for (uint32_t M = VsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            Fast.MaskedTexBits[18u + Slot] = uint8_t(TexBits[18u + Slot]);
        }
    }
    Fast.Prog = Prog;
    Fast.Valid = true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
