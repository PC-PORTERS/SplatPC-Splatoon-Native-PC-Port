#include "Backends/Vulkan/Gx2/VkProgramAsync.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace AsyncDetail {

using RegArray = std::array<uint32_t, Renderer::Gx2::LatteRegisterCount>;

std::mutex RegSnapMutex;
std::shared_ptr<const RegArray> CachedRegs;
uint64_t CachedRegGen{UINT64_MAX};
uint64_t CachedTexGen{UINT64_MAX};
uint64_t CachedPipeGen{UINT64_MAX};
uint64_t CachedShaderGen{UINT64_MAX};
uint32_t CachedPrimReg{UINT32_MAX};

std::shared_ptr<const RegArray> GetRegisterSnapshot(const RenderState& S) {
    std::lock_guard Lock(RegSnapMutex);
    const uint32_t PrimReg = S.Regs[0x2256u];
    if (CachedRegs && CachedRegGen == S.RegGeneration && CachedTexGen == S.TranslatorTexGen &&
        CachedPipeGen == S.PipelineRegGen && CachedShaderGen == S.ShaderGeneration && CachedPrimReg == PrimReg) {
        return CachedRegs;
    }
    auto Copy = std::make_shared<RegArray>(S.Regs);
    CachedRegs = Copy;
    CachedRegGen = S.RegGeneration;
    CachedTexGen = S.TranslatorTexGen;
    CachedPipeGen = S.PipelineRegGen;
    CachedShaderGen = S.ShaderGeneration;
    CachedPrimReg = PrimReg;
    return Copy;
}

Renderer::Gx2::ShaderProgramInfo ReadActivePixelProgram(const RenderState& S, const uint8_t* Mem) {
    if (S.PsFromRegs) {
        Renderer::Gx2::ShaderProgramInfo P{};
        P.Address = S.Regs[0xA210u] << 8;
        P.Size = S.Regs[0xA211u] << 3;
        if (!P.Address || !P.Size || !MemoryAccessible(Mem, P.Address, P.Size)) return {};
        return P;
    }
    if (!S.CurPs) return {};
    return Renderer::Gx2::ReadShaderProgramInfo({Mem, Common::MemoryLayout::ArenaEnd}, S.CurPs, true);
}

} // namespace AsyncDetail

Program* StoreCachedProgramIfAbsent(uint64_t Key, Program* Prog) {
    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    auto [It, Inserted] = LinkerDetail::ProgCache().try_emplace(Key, Prog);
    return It->second;
}

void PromoteProgramCompile(Program& Prog) {
    if (Prog.Compiled.Pending) LinkerDetail::GetQueue().Promote(Prog.Compiled.Pending);
    LinkerDetail::MarkDemandCompile(Prog.DemandState);
}

Program* EnqueueProgramAsync(const RenderState& S, const uint8_t* Mem, const Renderer::Gx2::ShaderProgramInfo& Vs,
                             const Renderer::Gx2::ShaderProgramInfo& Ps,
                             std::span<const Renderer::Gx2::R700FetchAttribute> Attrs, uint32_t Rect, uint32_t Points,
                             const Renderer::Gx2::ShaderProgramKeys& Keys, bool& OutReused) {
    OutReused = false;
    std::vector<uint8_t> VsBytes(Mem + Vs.Address, Mem + Vs.Address + Vs.Size);
    std::vector<uint8_t> PsBytes(Mem + Ps.Address, Mem + Ps.Address + Ps.Size);
    std::vector<Renderer::Gx2::R700FetchAttribute> AttrsVec(Attrs.begin(), Attrs.end());
    auto RegsSnap = AsyncDetail::GetRegisterSnapshot(S);
    const uint32_t CurVsAttribs = S.CurVsAttribs;
    const bool NegativeOneToOne = ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne;

    Program* Prog = nullptr;
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        auto& Cache = LinkerDetail::ProgCache();
        if (const auto It = Cache.find(Keys.ExactKey); It != Cache.end() && It->second) {
            OutReused = true;
            return It->second;
        }
        if (Keys.CanonKey) {
            if (const auto It = Cache.find(Keys.CanonKey); It != Cache.end() && It->second) {
                Cache[Keys.ExactKey] = It->second;
                OutReused = true;
                return It->second;
            }
        }

        auto Owned = std::make_unique<Program>();
        Prog = Owned.get();
        Prog->Id = LinkerDetail::NextProgramId()++;
        Prog->WarmKey = Keys.ExactKey;
        Prog->Rect = Rect;
        Prog->Points = (Points != 0u);
        Prog->AsyncAttempted = true;
        LinkerDetail::MarkDemandCompile(Prog->DemandState);
        ++Counters().UniformLookups;
        ++Counters().ProgramsLinked;

        LinkerDetail::OwnedPrograms().push_back(std::move(Owned));
        Cache[Keys.ExactKey] = Prog;
        if (Keys.CanonKey) Cache[Keys.CanonKey] = Prog;

        Prog->Compiled = LinkerDetail::GetQueue().Post(
            [Prog, ExactKey = Keys.ExactKey, CanonKey = Keys.CanonKey, Rect, Points, CurVsAttribs, NegativeOneToOne,
             VsBytes = std::move(VsBytes), PsBytes = std::move(PsBytes), AttrsVec = std::move(AttrsVec),
             RegsSnap = std::move(RegsSnap), VsAddr = Vs.Address, PsAddr = Ps.Address]() mutable {
                LinkerDetail::DemandCompileGuard Guard{&Prog->DemandState};
                std::string VsGlsl, PsGlsl;
                std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
                TranslationSpirvKeys SpirvKeys{};
                bool Loaded = LoadTranslation(ExactKey, VsGlsl, PsGlsl, Info, &SpirvKeys);
                if (!Loaded && CanonKey) Loaded = LoadTranslation(CanonKey, VsGlsl, PsGlsl, Info, &SpirvKeys);

                auto TranslateFromBytecode = [&]() {
                    const std::span<const uint32_t> Regs{RegsSnap->data(), RegsSnap->size()};
                    auto VsStage = ::SplatPortEngine::Renderer::Gx2::TranslateGx2VertexShader(
                        VsBytes, Regs, AttrsVec, CurVsAttribs, NegativeOneToOne);
                    auto PsStage =
                        ::SplatPortEngine::Renderer::Gx2::TranslateGx2PixelShader(PsBytes, Regs, NegativeOneToOne);
                    if (!VsStage.Ok || !PsStage.Ok) {
                        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
                            !VsStage.Ok ? "trans_vs" : "trans_ps", VsAddr, PsAddr, CurVsAttribs,
                            uint32_t(AttrsVec.size()));
                        return false;
                    }
                    Info[0] = VsStage.Info;
                    Info[1] = PsStage.Info;
                    VsGlsl = std::move(VsStage.Source);
                    PsGlsl = std::move(PsStage.Source);
                    if (VsGlsl.empty() || PsGlsl.empty()) {
                        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
                            "empty_glsl", VsAddr, PsAddr, uint32_t(VsGlsl.size()), uint32_t(PsGlsl.size()));
                        return false;
                    }
                    StoreTranslation(ExactKey, VsGlsl, PsGlsl, Info, CanonKey);
                    return true;
                };

                if (!Loaded && !TranslateFromBytecode()) return false;

                auto BuildFromState = [&](bool UseGlsl, bool UseSpirv) {
                    const uint64_t H = ComputeProgramSourceHash(VsGlsl.c_str(), PsGlsl.c_str(), Info, Rect, Points,
                                                                UseSpirv ? &SpirvKeys : nullptr);
                    Prog->Info = Info;
                    if (UseGlsl) {
                        Prog->VsSource = std::move(VsGlsl);
                        Prog->PsSource = std::move(PsGlsl);
                        if (Rect) {
                            Prog->GsSource = Renderer::Gx2::BuildRectGeometryShader(Prog->VsSource.c_str(), Rect == 2u);
                        }
                    } else {
                        Prog->VsKey = SpirvKeys.Vs;
                        Prog->PsKey = SpirvKeys.Ps;
                        Prog->GsKey = SpirvKeys.Gs;
                    }
                    if (!CompileProgramStages(*Prog, UseGlsl)) return false;
                    std::lock_guard InnerLock(LinkerDetail::LinkerMutex());
                    LinkerDetail::ProgramsBySource().try_emplace(H, Prog);
                    return true;
                };

                const bool HasGlsl = (!VsGlsl.empty() && !PsGlsl.empty());
                const bool HasSpirv = (SpirvKeys.Valid && SpirvKeys.Vs.Size != 0u && SpirvKeys.Ps.Size != 0u &&
                                       (!Rect || SpirvKeys.Gs.Size != 0u));
                if (HasGlsl || HasSpirv) {
                    if (BuildFromState(HasGlsl, HasSpirv)) return true;
                }
                if (Loaded && !HasGlsl) {
                    SpirvKeys = {};
                    if (TranslateFromBytecode()) return BuildFromState(true, false);
                }
                return false;
            },
            false);
    }
    return Prog;
}

bool EnsureProgramPixelGlslAsync(uint8_t* Mem, Program& Prog, bool AllowAsync) {
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        if (!Prog.PsSource.empty()) return true;
    }
    if (!AllowAsync) {
        if (Prog.PsGlslJob.Pending) {
            (void)Prog.PsGlslJob.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); });
        }
        EnsureProgramPixelGlsl(Mem, Prog);
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        return !Prog.PsSource.empty();
    }
    if (!Prog.PsGlslJob.Pending) {
        const auto Ps = AsyncDetail::ReadActivePixelProgram(State(), Mem);
        if (!Ps) return false;
        std::vector<uint8_t> PsBytes(Mem + Ps.Address, Mem + Ps.Address + Ps.Size);
        auto RegsSnap = AsyncDetail::GetRegisterSnapshot(State());
        const bool NegativeOneToOne = ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne;
        auto Demand = std::make_shared<std::atomic<uint8_t>>(1u);
        ::SplatPortEngine::Renderer::Vulkan::AdjustPendingShaderCompileCount(1);
        Prog.PsGlslJob = LinkerDetail::GetQueue().Post(
            [ProgPtr = &Prog, PsBytes = std::move(PsBytes), RegsSnap = std::move(RegsSnap), NegativeOneToOne,
             Demand = std::move(Demand)]() mutable {
                LinkerDetail::DemandCompileGuard Guard{Demand.get()};
                auto Stage = ::SplatPortEngine::Renderer::Gx2::TranslateGx2PixelShader(
                    PsBytes, {RegsSnap->data(), RegsSnap->size()}, NegativeOneToOne);
                if (!Stage.Ok || Stage.Source.empty()) return false;
                std::lock_guard Lock(LinkerDetail::LinkerMutex());
                if (ProgPtr->PsSource.empty()) ProgPtr->PsSource = std::move(Stage.Source);
                return true;
            },
            false);
        return false;
    }
    if (!Prog.PsGlslJob.Ready()) {
        LinkerDetail::GetQueue().Promote(Prog.PsGlslJob.Pending);
        return false;
    }
    return Prog.PsGlslJob.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); }) && !Prog.PsSource.empty();
}

void ShutdownProgramAsync() {
    std::lock_guard Lock(AsyncDetail::RegSnapMutex);
    AsyncDetail::CachedRegs.reset();
    AsyncDetail::CachedRegGen = UINT64_MAX;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
