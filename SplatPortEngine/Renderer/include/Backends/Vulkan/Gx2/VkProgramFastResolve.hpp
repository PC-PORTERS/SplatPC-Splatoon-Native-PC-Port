#pragma once

#include "Gx2/ShaderKey.hpp"
#include "Gx2/WriteWatch.hpp"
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
    uint64_t VsWriteGen{0};
    uint64_t PsWriteGen{0};
    uint32_t PsTexMask{0};
    uint32_t VsTexMask{0};
    bool TexReadsValid{false};
    bool StaticTrusted{false};
    std::array<uint8_t, 36> MaskedTexBits{};
    Program* Prog{nullptr};
    bool Valid{false};
};

struct LastResolvedProgram {
    const uint8_t* Mem{nullptr};
    uint32_t CurVs{0};
    uint32_t CurPs{0};
    uint32_t ActiveFetch{0};
    uint32_t CurVsAttribs{0};
    uint32_t Prim{0};
    uint32_t VsAddr{0};
    uint32_t VsSize{0};
    uint32_t PsAddr{0};
    uint32_t PsSize{0};
    uint64_t ShaderGen{0};
    uint64_t RegGen{0};
    uint64_t TexGen{0};
    uint64_t InvGen{0};
    uint64_t Epoch{0};
    uint64_t VsWriteGen{0};
    uint64_t PsWriteGen{0};
    bool StaticTrusted{false};
    Program* Prog{nullptr};
    bool Valid{false};
};

inline LastResolvedProgram& QuickProgramSlot() {
    static LastResolvedProgram Slot{};
    return Slot;
}

inline Program* TryQuickProgramHit(const RenderState& S, const uint8_t* Mem, uint32_t Prim, uint64_t Epoch) {
    auto& L = QuickProgramSlot();
    if (!L.Valid || S.VsFromRegs || S.PsFromRegs || !S.CurVs || !S.CurPs || L.Mem != Mem || L.CurVs != S.CurVs ||
        L.CurPs != S.CurPs || L.ActiveFetch != S.ActiveFetch || L.CurVsAttribs != S.CurVsAttribs || L.Prim != Prim ||
        L.ShaderGen != S.ShaderGeneration || L.RegGen != S.TranslatorRegGen || L.TexGen != S.TranslatorTexGen ||
        L.InvGen != S.ShaderInvalidationGen) {
        return nullptr;
    }
    if (L.Epoch != Epoch) {
        if (!L.StaticTrusted || !::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled() ||
            L.VsWriteGen != ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(L.VsAddr, L.VsSize) ||
            L.PsWriteGen != ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(L.PsAddr, L.PsSize)) {
            return nullptr;
        }
        L.Epoch = Epoch;
    }
    return L.Prog;
}

inline void StoreQuickProgramHit(const RenderState& S, const uint8_t* Mem, uint32_t Prim, uint32_t VsAddr,
                                 uint32_t VsSize, uint32_t PsAddr, uint32_t PsSize, uint64_t Epoch, Program* Prog) {
    if (!Prog || S.VsFromRegs || S.PsFromRegs || !S.CurVs || !S.CurPs) return;
    auto& L = QuickProgramSlot();
    L.Mem = Mem;
    L.CurVs = S.CurVs;
    L.CurPs = S.CurPs;
    L.ActiveFetch = S.ActiveFetch;
    L.CurVsAttribs = S.CurVsAttribs;
    L.Prim = Prim;
    L.VsAddr = VsAddr;
    L.VsSize = VsSize;
    L.PsAddr = PsAddr;
    L.PsSize = PsSize;
    L.ShaderGen = S.ShaderGeneration;
    L.RegGen = S.TranslatorRegGen;
    L.TexGen = S.TranslatorTexGen;
    L.InvGen = S.ShaderInvalidationGen;
    L.Epoch = Epoch;
    L.StaticTrusted = ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled();
    L.VsWriteGen = L.StaticTrusted ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(VsAddr, VsSize) : 0u;
    L.PsWriteGen = L.StaticTrusted ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(PsAddr, PsSize) : 0u;
    L.Prog = Prog;
    L.Valid = true;
}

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
        Fast.FetchRev != FetchRev || Fast.TranslatorRegGen != S.TranslatorRegGen || Fast.ShaderStamp != Stamp) {
        return nullptr;
    }
    if (Fast.Epoch != Epoch) {
        if (!Fast.StaticTrusted || !::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled() ||
            Fast.VsWriteGen != ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(VsAddr, VsSize) ||
            Fast.PsWriteGen != ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(PsAddr, PsSize)) {
            return nullptr;
        }
        Fast.Epoch = Epoch;
    }
    if (Fast.TranslatorTexGen != S.TranslatorTexGen) {
        if (!Fast.TexReadsValid) return nullptr;
        for (uint32_t M = Fast.PsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            const unsigned Base = Renderer::Gx2::TranslatorTextureBases[0] + Slot * 7u;
            const uint8_t Bits = uint8_t((S.Regs[Base] & 7u) | (((S.Regs[Base + 4u] >> 8) & 3u) << 3));
            if (Bits != Fast.MaskedTexBits[Slot]) return nullptr;
        }
        for (uint32_t M = Fast.VsTexMask; M != 0u; M &= M - 1u) {
            const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
            const unsigned Base = Renderer::Gx2::TranslatorTextureBases[1] + Slot * 7u;
            const uint8_t Bits = uint8_t((S.Regs[Base] & 7u) | (((S.Regs[Base + 4u] >> 8) & 3u) << 3));
            if (Bits != Fast.MaskedTexBits[18u + Slot]) return nullptr;
        }
        Fast.TranslatorTexGen = S.TranslatorTexGen;
    }
    return Fast.Prog;
}

inline void StoreFastResolveKey(FastResolveKey& Fast, const RenderState& S, const uint8_t* Mem, uint32_t VsAddr,
                                uint32_t VsSize, uint32_t PsAddr, uint32_t PsSize, uint64_t FetchRev, uint32_t Rect,
                                uint32_t Points, uint64_t Epoch, uint64_t Stamp, uint64_t VsWriteGen,
                                uint64_t PsWriteGen, bool StaticTrusted, bool ReadsValid, uint32_t PsTexMask,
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
    Fast.VsWriteGen = VsWriteGen;
    Fast.PsWriteGen = PsWriteGen;
    Fast.StaticTrusted = StaticTrusted;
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
