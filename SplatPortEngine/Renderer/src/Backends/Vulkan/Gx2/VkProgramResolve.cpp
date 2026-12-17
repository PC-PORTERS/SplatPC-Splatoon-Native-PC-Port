#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/ShaderProgram.hpp"
#include "MemoryLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkProgramAsync.hpp"
#include "Backends/Vulkan/Gx2/VkProgramFastResolve.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <cstring>
#include <future>
#include <mutex>
#include <span>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

Program* TryResolveProgramMemo(const RenderState& S, uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                               uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points, uint64_t& OutKey);
Program* LookupProgramMru(uint64_t ExactKey);
void InvalidateProgramMru(uint64_t ExactKey);
void RecordProgramMemo(const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                       uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                       const Renderer::Gx2::ShaderProgramKeys& Keys, Program* Prog);
void ResetProgramKeyMemo();

static Program* EnsureProgramCompiled(Program* Prog, bool AllowAsync) {
    if (!Prog) return nullptr;
    if (!Prog->Compiled.Ready()) {
        if (AllowAsync) {
            PromoteProgramCompile(*Prog);
            return nullptr;
        }
        if (!Prog->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); })) return nullptr;
    } else if (!Prog->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); })) {
        return nullptr;
    }
    return Prog->Valid ? Prog : nullptr;
}

Program* FindCachedProgram(uint64_t Key) {
    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    const auto& Cache = LinkerDetail::ProgCache();
    const auto It = Cache.find(Key);
    return It != Cache.end() ? It->second : nullptr;
}

void StoreCachedProgram(uint64_t Key, Program* Prog) {
    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    LinkerDetail::ProgCache()[Key] = Prog;
}

Program* LinkProgram(const char* VsGlsl, const char* PsGlsl,
                     const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect, uint32_t Points,
                     bool CountStats, bool& OutReused, bool Background, const TranslationSpirvKeys* SpirvKeys) {
    OutReused = false;
    const bool HasGlsl = (VsGlsl && *VsGlsl && PsGlsl && *PsGlsl);
    const bool HasSpirv = (SpirvKeys && SpirvKeys->Valid && SpirvKeys->Vs.Size != 0u && SpirvKeys->Ps.Size != 0u &&
                           (!Rect || SpirvKeys->Gs.Size != 0u));
    if (!HasGlsl && !HasSpirv) return nullptr;
    const uint64_t H = ComputeProgramSourceHash(VsGlsl, PsGlsl, Info, Rect, Points, HasSpirv ? SpirvKeys : nullptr);

    // Keep the miss path under lock so entries are fully built before reuse.
    Program* LinkedPtr = nullptr;
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        auto& Linked = LinkerDetail::ProgramsBySource()[H];
        if (Linked != nullptr) {
            OutReused = true;
            LinkedPtr = Linked;
        } else {
            auto Owned = std::make_unique<Program>();
            auto& P = *Owned;
            P.Id = LinkerDetail::NextProgramId()++;
            P.Info = Info;
            if (HasGlsl) {
                P.VsSource = VsGlsl;
                P.PsSource = PsGlsl;
                if (Rect) P.GsSource = Renderer::Gx2::BuildRectGeometryShader(VsGlsl, Rect == 2u);
            } else {
                P.VsKey = SpirvKeys->Vs;
                P.PsKey = SpirvKeys->Ps;
                P.GsKey = SpirvKeys->Gs;
            }
            P.Rect = Rect;
            P.Points = (Points != 0u);
            if (!Background) LinkerDetail::MarkDemandCompile(P.DemandState);
            ++Counters().UniformLookups;
            P.Compiled = LinkerDetail::GetQueue().Post(
                [Prog = &P, Background] {
                    LinkerDetail::DemandCompileGuard Guard{&Prog->DemandState};
                    return CompileProgramStages(*Prog, !Background);
                },
                Background);
            LinkerDetail::OwnedPrograms().push_back(std::move(Owned));
            Linked = &P;
            LinkedPtr = &P;
        }
    }
    if (CountStats) ++(OutReused ? Counters().ProgramsReused : Counters().ProgramsLinked);
    if (!Background && !LinkedPtr->Compiled.Ready()) {
        if (!LinkedPtr->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); })) return nullptr;
    }
    return LinkedPtr;
}

static Renderer::Gx2::ShaderProgramInfo ActiveShaderProgram(RenderState& S, uint8_t* Mem, bool Pixel) {
    if (Pixel ? S.PsFromRegs : S.VsFromRegs) {
        const uint32_t Start = Pixel ? 0xA210u : 0xA216u;
        Renderer::Gx2::ShaderProgramInfo P{};
        P.Address = S.Regs[Start] << 8;
        P.Size = S.Regs[Start + 1u] << 3;
        if (!P.Address || !P.Size || !MemoryAccessible(Mem, P.Address, P.Size)) return {};
        return P;
    }
    const uint32_t Descriptor = Pixel ? S.CurPs : S.CurVs;
    if (!Descriptor) return {};
    auto& Cached = Pixel ? S.CurPsInfo : S.CurVsInfo;
    if (!Cached)
        Cached = Renderer::Gx2::ReadShaderProgramInfo({Mem, Common::MemoryLayout::ArenaEnd}, Descriptor, Pixel);
    return Cached;
}

Program* ResolveActiveProgram(uint8_t* Mem) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Shader);
    auto& S = State();
    const uint32_t Prim = S.Regs[0x2256u] & 31u;
    const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    const bool AllowAsync = CanAsyncSkipDraw(S);
    if (Program* Quick = TryQuickProgramHit(S, Mem, Prim, Epoch)) return EnsureProgramCompiled(Quick, AllowAsync);
    WarmStart();
    const auto Vs = ActiveShaderProgram(S, Mem, false);
    const auto Ps = ActiveShaderProgram(S, Mem, true);
    if (!Vs || !Ps) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
            !Vs ? "no_vs" : "no_ps", S.VsFromRegs ? S.Regs[0xA216u] : S.CurVs, S.PsFromRegs ? S.Regs[0xA210u] : S.CurPs,
            (S.VsFromRegs ? 1u : 0u) | (S.PsFromRegs ? 2u : 0u), S.CurrentFboId);
        return nullptr;
    }

    const auto* Fs = S.FindFetchInfo(S.ActiveFetch);
    const std::span<const Renderer::Gx2::R700FetchAttribute> Attrs =
        Fs ? std::span<const Renderer::Gx2::R700FetchAttribute>(Fs->Attributes)
           : std::span<const Renderer::Gx2::R700FetchAttribute>{};
    const uint64_t FetchRev = Fs ? Fs->Revision : 0u;
    const uint32_t Rect = (Prim == 0x11u) ? 1u : ((Prim == 0x13u || Prim == 0x14u) ? 2u : 0u);
    const uint32_t Points = (Prim == 0x01u) ? 1u : 0u;

    auto TryUseExisting = [&](Program* P, const char* Tag, bool& OutShouldFallback) -> Program* {
        OutShouldFallback = false;
        if (!P) return nullptr;
        if (Program* Out = EnsureProgramCompiled(P, AllowAsync)) return Out;
        if (!P->Compiled.Ready()) {
            ::SplatPortEngine::Renderer::Vulkan::RecordAsyncSkippedDraw();
            return nullptr;
        }
        if (!P->VsSource.empty() || P->AsyncAttempted) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(Tag, Vs.Address, Ps.Address, P->Id,
                                                                            P->Valid ? 1u : 0u);
            if (AllowAsync) ::SplatPortEngine::Renderer::Vulkan::RecordAsyncSkippedDraw();
            return nullptr;
        }
        OutShouldFallback = true;
        return nullptr;
    };

    bool ShouldFallback = false;
    uint64_t MemoKey = 0u;
    if (Program* FastHit =
            TryResolveProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, MemoKey)) {
        if (Program* Out = TryUseExisting(FastHit, "ensure_fast", ShouldFallback)) {
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        if (!ShouldFallback) return nullptr;
    }

    const auto Keys = Renderer::Gx2::ComputeShaderKeys({Mem + Vs.Address, Vs.Size}, {Mem + Ps.Address, Ps.Size}, S.Regs,
                                                       Attrs, S.CurVsAttribs, Rect, Points);
    if (Program* Hit = LookupProgramMru(Keys.ExactKey)) {
        if (Program* Out = TryUseExisting(Hit, "ensure_exact", ShouldFallback)) {
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Out);
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        if (!ShouldFallback) return nullptr;
    }
    if (Program* CachedCanon = FindCachedProgram(Keys.CanonKey)) {
        if (Program* Out = TryUseExisting(CachedCanon, "ensure_canon", ShouldFallback)) {
            StoreCachedProgram(Keys.ExactKey, Out);
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Out);
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        if (!ShouldFallback) return nullptr;
    }
    if (ShouldFallback) {
        InvalidateProgramMru(Keys.ExactKey);
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        LinkerDetail::ProgCache().erase(Keys.ExactKey);
        if (Keys.CanonKey) LinkerDetail::ProgCache().erase(Keys.CanonKey);
    }

    if (AllowAsync) {
        bool Reused = false;
        Program* Queued = EnqueueProgramAsync(S, Mem, Vs, Ps, Attrs, Rect, Points, Keys, Reused);
        if (Queued && !Reused) WarmRecordProgram(Keys.ExactKey, Rect, Points);
        if (Program* Out = EnsureProgramCompiled(Queued, true)) {
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Out);
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        ::SplatPortEngine::Renderer::Vulkan::RecordAsyncSkippedDraw();
        return nullptr;
    }

    std::string VsGlsl, PsGlsl;
    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    TranslationSpirvKeys SpirvKeys{};
    Program* Prog = nullptr;
    if (LoadTranslation(Keys.ExactKey, VsGlsl, PsGlsl, Info, &SpirvKeys) ||
        LoadTranslation(Keys.CanonKey, VsGlsl, PsGlsl, Info, &SpirvKeys)) {
        bool Reused = false;
        Prog = LinkProgram(VsGlsl.c_str(), PsGlsl.c_str(), Info, Rect, Points, true, Reused, false, &SpirvKeys);
    }
    if (!Prog) {
        const std::span<const uint8_t> VsBytes{Mem + Vs.Address, Vs.Size};
        const std::span<const uint8_t> PsBytes{Mem + Ps.Address, Ps.Size};
        const std::span<const uint32_t> Regs{S.Regs.data(), S.Regs.size()};
        const bool NegativeOneToOne = ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne;
        auto VsStage = ::SplatPortEngine::Renderer::Gx2::TranslateGx2VertexShader(VsBytes, Regs, Attrs, S.CurVsAttribs,
                                                                                  NegativeOneToOne);
        auto PsStage = ::SplatPortEngine::Renderer::Gx2::TranslateGx2PixelShader(PsBytes, Regs, NegativeOneToOne);
        if (!VsStage.Ok || !PsStage.Ok) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
                !VsStage.Ok ? "trans_vs" : "trans_ps", Vs.Address, Ps.Address, S.CurVsAttribs, uint32_t(Attrs.size()));
            return nullptr;
        }
        Info[0] = VsStage.Info;
        Info[1] = PsStage.Info;
        VsGlsl = std::move(VsStage.Source);
        PsGlsl = std::move(PsStage.Source);
        if (VsGlsl.empty() || PsGlsl.empty()) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
                "empty_glsl", Vs.Address, Ps.Address, uint32_t(VsGlsl.size()), uint32_t(PsGlsl.size()));
            return nullptr;
        }
        StoreTranslation(Keys.ExactKey, VsGlsl, PsGlsl, Info, Keys.CanonKey);
        bool Reused = false;
        Prog = LinkProgram(VsGlsl.c_str(), PsGlsl.c_str(), Info, Rect, Points, true, Reused, false);
    }
    if (!Prog) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail("link_fail", Vs.Address, Ps.Address, Rect,
                                                                        Points);
        return nullptr;
    }
    if (!Prog->WarmKey) Prog->WarmKey = Keys.ExactKey;
    WarmRecordProgram(Keys.ExactKey, Rect, Points);
    StoreCachedProgram(Keys.ExactKey, Prog);
    if (Keys.CanonKey) StoreCachedProgram(Keys.CanonKey, Prog);
    RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Prog);
    if (Program* Out = EnsureProgramCompiled(Prog, false)) {
        StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
        return Out;
    }
    return nullptr;
}

void EnsureProgramPixelGlsl(uint8_t* Mem, Program& Prog) {
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        if (!Prog.PsSource.empty()) return;
    }
    const auto Ps = ActiveShaderProgram(State(), Mem, true);
    if (!Ps) return;
    const auto& Regs = State().Regs;
    const bool NegativeOneToOne = ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne;
    auto Stage = ::SplatPortEngine::Renderer::Gx2::TranslateGx2PixelShader(
        {Mem + Ps.Address, Ps.Size}, {Regs.data(), Regs.size()}, NegativeOneToOne);
    if (!Stage.Ok || Stage.Source.empty()) return;
    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    if (Prog.PsSource.empty()) Prog.PsSource = std::move(Stage.Source);
}

void ShutdownLinkerAndQueues() {
    ResetProgramKeyMemo();
    ShutdownProgramAsync();
    LinkerDetail::QueueSlot().reset();
    LinkerDetail::ProgCache().clear();
    LinkerDetail::ProgramsBySource().clear();
    LinkerDetail::OwnedPrograms().clear();
    LinkerDetail::ProgramLayoutCache().clear();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
