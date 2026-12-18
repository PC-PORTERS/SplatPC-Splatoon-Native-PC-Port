#include "Gx2/Perf.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkProgramExactMemo.hpp"
#include "Backends/Vulkan/Gx2/VkProgramFastResolve.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

using ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration;
using ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled;

namespace ProgramMemoDetail {

std::array<ProgMruEntry, 256> ProgMru{};
std::array<std::vector<ExactKeyMemoEntry>, 2048> MemoSets{};
ExactKeyMemoEntry* LastMemo{nullptr};
std::array<FastResolveKey, 1024> FastResolveMru{};
BlockInvalidationTable ShaderInvalidations;

bool MemoMatches(ExactKeyMemoEntry& M, const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize,
                 uint32_t PsAddr, uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                 uint64_t VsWritten, uint64_t PsWritten, uint64_t Batch, uint64_t Epoch, uint64_t Stamp,
                 uint64_t VsWGen, uint64_t PsWGen) {
    if (!M.Valid || M.Mem != Mem || M.VsAddr != VsAddr || M.VsSize != VsSize || M.PsAddr != PsAddr ||
        M.PsSize != PsSize || M.Rect != Rect || M.Points != Points || M.CurVsAttribs != S.CurVsAttribs ||
        M.FetchRev != FetchRev || !ExactMemoRegistersMatch(M, S)) {
        return false;
    }
    const bool Untracked = (VsWritten == Renderer::Gx2::WriteUntracked || PsWritten == Renderer::Gx2::WriteUntracked);
    const bool TrackWrites = Untracked && GuestWriteTrackingEnabled();
    if (M.ShaderStamp == Stamp) {
        if (Untracked && M.VerifiedEpoch == Epoch &&
            (!TrackWrites || M.StableEpochs < 2u || (M.VsWriteGen == VsWGen && M.PsWriteGen == PsWGen))) {
            return true;
        }
        if (Untracked && TrackWrites && M.StableEpochs >= 2u && M.VsWriteGen == VsWGen && M.PsWriteGen == PsWGen) {
            M.VerifiedEpoch = Epoch;
            return true;
        }
        if (!Untracked && Batch != 0u && Batch == M.WatchBatch && VsWritten == M.VsWritten && PsWritten == M.PsWritten)
            return true;
    }
    if (M.VsBytes.size() != VsSize || M.PsBytes.size() != PsSize ||
        std::memcmp(M.VsBytes.data(), Mem + VsAddr, VsSize) != 0 ||
        std::memcmp(M.PsBytes.data(), Mem + PsAddr, PsSize) != 0) {
        return false;
    }
    if (Untracked && M.VerifiedEpoch != Epoch && M.StableEpochs < 255u) ++M.StableEpochs;
    M.ShaderStamp = Stamp;
    M.VerifiedEpoch = Epoch;
    M.WatchBatch = Batch;
    M.VsWritten = VsWritten;
    M.PsWritten = PsWritten;
    M.VsWriteGen = VsWGen;
    M.PsWriteGen = PsWGen;
    return true;
}

} // namespace ProgramMemoDetail

Program* TryResolveProgramMemo(const RenderState& S, uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                               uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points, uint64_t& OutKey) {
    const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    const uint64_t Stamp = ProgramMemoDetail::ShaderInvalidations.QueryStamp(VsAddr, VsSize) ^
                           (ProgramMemoDetail::ShaderInvalidations.QueryStamp(PsAddr, PsSize) * 0x9E3779B97F4A7C15ull);
    const uint32_t Sig = ProgramMemoStateSig(S);
    auto& Fast = ProgramMemoDetail::FastResolveMru[FastResolveSlotIndex(VsAddr, PsAddr, Rect, Points, Sig,
                                                                        ProgramMemoDetail::FastResolveMru.size())];
    if (Program* HitFast =
            TryFastResolveLookup(Fast, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev, Rect, Points, Epoch, Stamp)) {
        return HitFast;
    }

    Renderer::Gx2::WriteRange Checks[2] = {{VsAddr, VsSize}, {PsAddr, PsSize}};
    Renderer::Gx2::WriteGenerations(Mem, Checks, 2u);
    const uint64_t VsWritten = Checks[0].Generation, PsWritten = Checks[1].Generation,
                   Batch = Renderer::Gx2::WriteWatchBatchId();
    const bool TrackWrites = GuestWriteTrackingEnabled() && VsWritten == Renderer::Gx2::WriteUntracked &&
                             PsWritten == Renderer::Gx2::WriteUntracked;
    const uint64_t VsWGen = TrackWrites ? GuestWriteGeneration(VsAddr, VsSize) : 0u;
    const uint64_t PsWGen = TrackWrites ? GuestWriteGeneration(PsAddr, PsSize) : 0u;

    ExactKeyMemoEntry* Slot = nullptr;
    if (ProgramMemoDetail::LastMemo &&
        ProgramMemoDetail::MemoMatches(*ProgramMemoDetail::LastMemo, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev,
                                       Rect, Points, VsWritten, PsWritten, Batch, Epoch, Stamp, VsWGen, PsWGen)) {
        Slot = ProgramMemoDetail::LastMemo;
    } else {
        auto& Set = ProgramMemoDetail::MemoSets[ProgramMemoSetIndex(VsAddr, PsAddr, S.CurVsAttribs, Rect, Points, Sig,
                                                                    ProgramMemoDetail::MemoSets.size())];
        for (size_t I = 0u; I < Set.size(); ++I) {
            if (ProgramMemoDetail::MemoMatches(Set[I], S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev, Rect, Points,
                                               VsWritten, PsWritten, Batch, Epoch, Stamp, VsWGen, PsWGen)) {
                if (I > 0u) std::swap(Set[0], Set[I]);
                Slot = ProgramMemoDetail::LastMemo = &Set[0];
                break;
            }
        }
    }
    if (!Slot) return nullptr;

    OutKey = Slot->ExactKey;
    auto& Pm = ProgramMemoDetail::ProgMru[OutKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    Program* Hit = (Pm.Valid && Pm.Key == OutKey && Pm.Prog) ? Pm.Prog : FindCachedProgram(OutKey);
    if (!Hit) return nullptr;
    Pm = {OutKey, Hit, true};
    if (VsWritten == Renderer::Gx2::WriteUntracked && PsWritten == Renderer::Gx2::WriteUntracked) {
        StoreFastResolveKey(Fast, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev, Rect, Points, Epoch, Stamp, VsWGen,
                            PsWGen, TrackWrites && Slot->StableEpochs >= 2u, Slot->ReadsValid, Slot->PsTexMask,
                            Slot->VsTexMask, Slot->TexBits.data(), Hit);
    }
    return Hit;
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

void InvalidateProgramMru(uint64_t ExactKey) {
    auto& Pm = ProgramMemoDetail::ProgMru[ExactKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    if (Pm.Valid && Pm.Key == ExactKey) Pm = {};
}

void RecordProgramMemo(const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                       uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                       const Renderer::Gx2::ShaderProgramKeys& Keys, Program* Prog) {
    if (!Prog) return;
    auto& Pm = ProgramMemoDetail::ProgMru[Keys.ExactKey & (ProgramMemoDetail::ProgMru.size() - 1u)];
    Pm = {Keys.ExactKey, Prog, true};

    const uint32_t Sig = ProgramMemoStateSig(S);
    auto& Set = ProgramMemoDetail::MemoSets[ProgramMemoSetIndex(VsAddr, PsAddr, S.CurVsAttribs, Rect, Points, Sig,
                                                                ProgramMemoDetail::MemoSets.size())];
    if (Set.size() >= 64u) Set.pop_back();
    Set.emplace_back();
    if (Set.size() > 1u) std::swap(Set[0], Set.back());
    auto& M = Set[0];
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
    constexpr unsigned PsInputWord = Renderer::Gx2::ExactWordIndex(0xA191u);
    for (unsigned I = 0u; I < Renderer::Gx2::ExactKeyRegisterCount; ++I)
        M.Words[I] =
            (I >= PsInputWord + PsInputs && I < PsInputWord + 32u) ? 0u : S.Regs[Renderer::Gx2::ExactKeyRegisters[I]];
    for (unsigned Stage = 0u; Stage < 2u; ++Stage) {
        const unsigned Base = Renderer::Gx2::TranslatorTextureBases[Stage];
        for (unsigned Slot = 0u; Slot < 18u; ++Slot)
            M.TexBits[Stage * 18u + Slot] =
                (S.Regs[Base + Slot * 7u] & 7u) | (((S.Regs[Base + Slot * 7u + 4u] >> 8) & 3u) << 3);
    }
    M.VsBytes.assign(Mem + VsAddr, Mem + VsAddr + VsSize);
    M.PsBytes.assign(Mem + PsAddr, Mem + PsAddr + PsSize);
    Renderer::Gx2::WriteRange Checks[2] = {{VsAddr, VsSize}, {PsAddr, PsSize}};
    Renderer::Gx2::WriteGenerations(Mem, Checks, 2u);
    M.VsWritten = Checks[0].Generation;
    M.PsWritten = Checks[1].Generation;
    M.WatchBatch = Renderer::Gx2::WriteWatchBatchId();
    M.VerifiedEpoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    M.StableEpochs = 0u;
    const bool TrackWrites = GuestWriteTrackingEnabled() && M.VsWritten == Renderer::Gx2::WriteUntracked &&
                             M.PsWritten == Renderer::Gx2::WriteUntracked;
    M.VsWriteGen = TrackWrites ? GuestWriteGeneration(VsAddr, VsSize) : 0u;
    M.PsWriteGen = TrackWrites ? GuestWriteGeneration(PsAddr, PsSize) : 0u;
    M.ShaderStamp = ProgramMemoDetail::ShaderInvalidations.QueryStamp(VsAddr, VsSize) ^
                    (ProgramMemoDetail::ShaderInvalidations.QueryStamp(PsAddr, PsSize) * 0x9E3779B97F4A7C15ull);
    M.ExactKey = Keys.ExactKey;
    M.Valid = true;
    ProgramMemoDetail::LastMemo = &M;
    if (M.VsWritten == Renderer::Gx2::WriteUntracked && M.PsWritten == Renderer::Gx2::WriteUntracked) {
        auto& Fast = ProgramMemoDetail::FastResolveMru[FastResolveSlotIndex(VsAddr, PsAddr, Rect, Points, Sig,
                                                                            ProgramMemoDetail::FastResolveMru.size())];
        StoreFastResolveKey(Fast, S, Mem, VsAddr, VsSize, PsAddr, PsSize, FetchRev, Rect, Points, M.VerifiedEpoch,
                            M.ShaderStamp, M.VsWriteGen, M.PsWriteGen, false, M.ReadsValid, M.PsTexMask, M.VsTexMask,
                            M.TexBits.data(), Prog);
    }
}

void InvalidateShaderCache(uint32_t Addr, uint32_t Size) {
    ProgramMemoDetail::ShaderInvalidations.Invalidate(Addr, Size);
    ++State().ShaderInvalidationGen;
    QuickProgramSlot().Valid = false;
    ProgramMemoDetail::FastResolveMru.fill({});
}

void ResetProgramKeyMemo() {
    ProgramMemoDetail::ProgMru.fill({});
    for (auto& Set : ProgramMemoDetail::MemoSets) Set.clear();
    ProgramMemoDetail::LastMemo = nullptr;
    QuickProgramSlot() = {};
    ProgramMemoDetail::FastResolveMru.fill({});
    ProgramMemoDetail::ShaderInvalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
