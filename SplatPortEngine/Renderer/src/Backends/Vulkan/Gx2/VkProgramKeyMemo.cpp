#include "Gx2/Perf.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace ProgramMemoDetail {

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
    std::array<uint32_t, ExactKeyRegisterCount> Words{};
    std::array<uint32_t, 36> TexBits{};
    std::vector<uint8_t> VsBytes;
    std::vector<uint8_t> PsBytes;
    uint64_t VsWritten{WriteUntracked};
    uint64_t PsWritten{WriteUntracked};
    uint64_t WatchBatch{0};
    uint64_t VerifiedEpoch{0};
    uint64_t ShaderStamp{0};
    uint64_t ExactKey{0};
    bool Valid{false};
};

std::array<ProgMruEntry, 64> ProgMru{};
std::array<ExactKeyMemoEntry, 2048> Memos{};
ExactKeyMemoEntry* LastMemo{nullptr};
BlockInvalidationTable ShaderInvalidations;

size_t MemoSlotIndex(uint32_t VsAddr, uint32_t PsAddr, uint32_t Attribs, uint32_t Rect, uint32_t Points) {
    uint32_t H = VsAddr * 2654435761u ^ PsAddr * 2246822519u ^ (Attribs << 7) ^ (Rect << 11) ^ (Points << 13);
    H ^= H >> 16;
    return size_t(H) & (Memos.size() - 1u);
}

bool RegistersMatch(const ExactKeyMemoEntry& M, const RenderState& S) {
    const uint32_t PsInputs = std::min<uint32_t>(S.Regs[0xA1B3u] & 0x3Fu, 32u);
    constexpr unsigned PsInputWord = ExactWordIndex(0xA191u);
    constexpr unsigned VsParamFirst = ExactWordIndex(0xA185u);
    constexpr unsigned VsParamLast = ExactWordIndex(0xA18Eu);

    for (unsigned I = 0u; I < ExactKeyRegisterCount; ++I) {
        if (I >= VsParamFirst && I <= VsParamLast) {
            const unsigned K = I - VsParamFirst;
            if (M.ReadsValid && (K >= 8u || ((M.VsParamMask >> (K * 4u)) & 0xFu) == 0u)) continue;
        }
        const uint32_t W = (I >= PsInputWord + PsInputs && I < PsInputWord + 32u) ? 0u : S.Regs[ExactKeyRegisters[I]];
        if (W != M.Words[I]) return false;
    }

    for (unsigned Stage = 0u; Stage < 2u; ++Stage) {
        const unsigned Base = TranslatorTextureBases[Stage];
        const uint32_t Mask = Stage == 0u ? M.PsTexMask : M.VsTexMask;
        for (unsigned Slot = 0u; Slot < 18u; ++Slot) {
            if (M.ReadsValid && ((Mask >> Slot) & 1u) == 0u) continue;
            const uint32_t Bits = (S.Regs[Base + Slot * 7u] & 7u) | (((S.Regs[Base + Slot * 7u + 4u] >> 8) & 3u) << 3);
            if (Bits != M.TexBits[Stage * 18u + Slot]) return false;
        }
    }
    return true;
}

bool MemoMatches(ExactKeyMemoEntry& M, const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize,
                 uint32_t PsAddr, uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                 uint64_t VsWritten, uint64_t PsWritten, uint64_t Batch, uint64_t Epoch, uint64_t Stamp) {
    if (!M.Valid || M.Mem != Mem || M.VsAddr != VsAddr || M.VsSize != VsSize || M.PsAddr != PsAddr ||
        M.PsSize != PsSize || M.Rect != Rect || M.Points != Points || M.CurVsAttribs != S.CurVsAttribs ||
        M.FetchRev != FetchRev) {
        return false;
    }
    if (!RegistersMatch(M, S)) return false;
    const bool Untracked = (VsWritten == WriteUntracked || PsWritten == WriteUntracked);
    if (M.ShaderStamp == Stamp &&
        ((Untracked && M.VerifiedEpoch == Epoch) || (!Untracked && Batch != 0u && Batch == M.WatchBatch &&
                                                     VsWritten == M.VsWritten && PsWritten == M.PsWritten))) {
        return true;
    }
    if (M.VsBytes.size() != VsSize || M.PsBytes.size() != PsSize ||
        std::memcmp(M.VsBytes.data(), Mem + VsAddr, VsSize) != 0 ||
        std::memcmp(M.PsBytes.data(), Mem + PsAddr, PsSize) != 0) {
        return false;
    }
    M.ShaderStamp = Stamp;
    M.VerifiedEpoch = Epoch;
    M.WatchBatch = Batch;
    M.VsWritten = VsWritten;
    M.PsWritten = PsWritten;
    return true;
}

} // namespace ProgramMemoDetail

Program* TryResolveProgramMemo(const RenderState& S, uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                               uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points, uint64_t& OutKey) {
    WriteRange Checks[2] = {{VsAddr, VsSize}, {PsAddr, PsSize}};
    WriteGenerations(Mem, Checks, 2u);
    const uint64_t VsWritten = Checks[0].Generation;
    const uint64_t PsWritten = Checks[1].Generation;
    const uint64_t Batch = WriteWatchBatchId();
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    const uint64_t Stamp = ProgramMemoDetail::ShaderInvalidations.QueryStamp(VsAddr, VsSize) ^
                           (ProgramMemoDetail::ShaderInvalidations.QueryStamp(PsAddr, PsSize) * 0x9E3779B97F4A7C15ull);

    ProgramMemoDetail::ExactKeyMemoEntry* Slot = nullptr;
    if (ProgramMemoDetail::LastMemo &&
        ProgramMemoDetail::MemoMatches(*ProgramMemoDetail::LastMemo, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev,
                                       Rect, Points, VsWritten, PsWritten, Batch, Epoch, Stamp)) {
        Slot = ProgramMemoDetail::LastMemo;
    } else {
        auto& Cand =
            ProgramMemoDetail::Memos[ProgramMemoDetail::MemoSlotIndex(VsAddr, PsAddr, S.CurVsAttribs, Rect, Points)];
        if (ProgramMemoDetail::MemoMatches(Cand, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev, Rect, Points,
                                           VsWritten, PsWritten, Batch, Epoch, Stamp)) {
            Slot = &Cand;
            ProgramMemoDetail::LastMemo = Slot;
        }
    }
    if (!Slot) return nullptr;

    OutKey = Slot->ExactKey;
    auto& Pm = ProgramMemoDetail::ProgMru[OutKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    if (Pm.Valid && Pm.Key == OutKey && Pm.Prog) return Pm.Prog;
    if (Program* Hit = FindCachedProgram(OutKey)) {
        Pm = {OutKey, Hit, true};
        return Hit;
    }
    return nullptr;
}

Program* LookupProgramMru(uint64_t ExactKey) {
    auto& Pm = ProgramMemoDetail::ProgMru[ExactKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    if (Pm.Valid && Pm.Key == ExactKey && Pm.Prog) return Pm.Prog;
    if (Program* Hit = FindCachedProgram(ExactKey)) {
        Pm = {ExactKey, Hit, true};
        return Hit;
    }
    return nullptr;
}

void RecordProgramMemo(const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                       uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                       const ShaderProgramKeys& Keys, Program* Prog) {
    if (!Prog) return;
    auto& Pm = ProgramMemoDetail::ProgMru[Keys.ExactKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    Pm = {Keys.ExactKey, Prog, true};

    auto& M = ProgramMemoDetail::Memos[ProgramMemoDetail::MemoSlotIndex(VsAddr, PsAddr, S.CurVsAttribs, Rect, Points)];
    M.Mem = Mem;
    M.VsAddr = VsAddr;
    M.VsSize = VsSize;
    M.PsAddr = PsAddr;
    M.PsSize = PsSize;
    M.Rect = Rect;
    M.Points = Points;
    M.CurVsAttribs = S.CurVsAttribs;
    M.FetchRev = FetchRev;
    M.ReadsValid = Keys.VsReads.Valid && Keys.PsReads.Valid;
    M.VsParamMask = Keys.VsReads.VsParameterMask;
    M.PsTexMask = Keys.PsReads.TextureUnitMask;
    M.VsTexMask = Keys.VsReads.TextureUnitMask;

    const uint32_t PsInputs = std::min<uint32_t>(S.Regs[0xA1B3u] & 0x3Fu, 32u);
    constexpr unsigned PsInputWord = ExactWordIndex(0xA191u);
    for (unsigned I = 0u; I < ExactKeyRegisterCount; ++I) {
        M.Words[I] = (I >= PsInputWord + PsInputs && I < PsInputWord + 32u) ? 0u : S.Regs[ExactKeyRegisters[I]];
    }
    for (unsigned Stage = 0u; Stage < 2u; ++Stage) {
        const unsigned Base = TranslatorTextureBases[Stage];
        for (unsigned Slot = 0u; Slot < 18u; ++Slot) {
            M.TexBits[Stage * 18u + Slot] =
                (S.Regs[Base + Slot * 7u] & 7u) | (((S.Regs[Base + Slot * 7u + 4u] >> 8) & 3u) << 3);
        }
    }
    M.VsBytes.assign(Mem + VsAddr, Mem + VsAddr + VsSize);
    M.PsBytes.assign(Mem + PsAddr, Mem + PsAddr + PsSize);
    WriteRange Checks[2] = {{VsAddr, VsSize}, {PsAddr, PsSize}};
    WriteGenerations(Mem, Checks, 2u);
    M.VsWritten = Checks[0].Generation;
    M.PsWritten = Checks[1].Generation;
    M.WatchBatch = WriteWatchBatchId();
    M.VerifiedEpoch = FrameEpoch.load(std::memory_order_relaxed);
    M.ShaderStamp = ProgramMemoDetail::ShaderInvalidations.QueryStamp(VsAddr, VsSize) ^
                    (ProgramMemoDetail::ShaderInvalidations.QueryStamp(PsAddr, PsSize) * 0x9E3779B97F4A7C15ull);
    M.ExactKey = Keys.ExactKey;
    M.Valid = true;
    ProgramMemoDetail::LastMemo = &M;
}

void InvalidateShaderCache(uint32_t Addr, uint32_t Size) {
    ProgramMemoDetail::ShaderInvalidations.Invalidate(Addr, Size);
}

void ResetProgramKeyMemo() {
    ProgramMemoDetail::ProgMru.fill({});
    for (auto& M : ProgramMemoDetail::Memos) M = {};
    ProgramMemoDetail::LastMemo = nullptr;
    ProgramMemoDetail::ShaderInvalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
