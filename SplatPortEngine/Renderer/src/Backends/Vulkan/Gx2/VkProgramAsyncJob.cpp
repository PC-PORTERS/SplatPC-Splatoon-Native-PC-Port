#include "Backends/Vulkan/Gx2/VkProgramAsync.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Gx2/ShaderTranslator.hpp"

#include <array>
#include <mutex>
#include <string>
#include <utility>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace AsyncJobDetail {

static bool TranslateAsyncJob(const AsyncCompileJob& Job, std::string& OutVs, std::string& OutPs,
                              std::array<Renderer::Gx2::R700TranslationInfo, 2>& OutInfo) {
    const std::span<const uint32_t> Regs{Job.RegsSnap->data(), Job.RegsSnap->size()};
    auto Vs = ::SplatPortEngine::Renderer::Gx2::TranslateGx2VertexShader(Job.VsBytes, Regs, Job.AttrsVec,
                                                                         Job.CurVsAttribs, Job.NegativeOneToOne);
    auto Ps = ::SplatPortEngine::Renderer::Gx2::TranslateGx2PixelShader(Job.PsBytes, Regs, Job.NegativeOneToOne);
    if (!Vs.Ok || !Ps.Ok) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
            !Vs.Ok ? "trans_vs" : "trans_ps", Job.VsAddr, Job.PsAddr, Job.CurVsAttribs, uint32_t(Job.AttrsVec.size()));
        return false;
    }
    OutInfo[0] = Vs.Info;
    OutInfo[1] = Ps.Info;
    OutVs = std::move(Vs.Source);
    OutPs = std::move(Ps.Source);
    if (OutVs.empty() || OutPs.empty()) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail("empty_glsl", Job.VsAddr, Job.PsAddr,
                                                                        uint32_t(OutVs.size()), uint32_t(OutPs.size()));
        return false;
    }
    StoreTranslation(Job.ExactKey, OutVs, OutPs, OutInfo, Job.CanonKey);
    return true;
}

static bool BuildAsyncJobProgram(const AsyncCompileJob& Job, std::string& VsGlsl, std::string& PsGlsl,
                                 const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info,
                                 const TranslationSpirvKeys* SpirvKeys, bool UseGlsl) {
    const uint64_t H = ComputeProgramSourceHash(VsGlsl.c_str(), PsGlsl.c_str(), Info, Job.Rect, Job.Points, SpirvKeys);
    Program& Prog = *Job.Prog;
    Prog.Info = Info;
    if (UseGlsl) {
        Prog.VsSource = std::move(VsGlsl);
        Prog.PsSource = std::move(PsGlsl);
        if (Job.Rect) Prog.GsSource = Renderer::Gx2::BuildRectGeometryShader(Prog.VsSource.c_str(), Job.Rect == 2u);
    } else if (SpirvKeys) {
        Prog.VsKey = SpirvKeys->Vs;
        Prog.PsKey = SpirvKeys->Ps;
        Prog.GsKey = SpirvKeys->Gs;
    }
    if (!CompileProgramStages(Prog, UseGlsl)) return false;
    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    LinkerDetail::ProgramsBySource().try_emplace(H, &Prog);
    return true;
}

static bool LoadCachedTranslation(const AsyncCompileJob& Job, std::string& VsGlsl, std::string& PsGlsl,
                                  std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info,
                                  TranslationSpirvKeys& SpirvKeys) {
    if (LoadTranslation(Job.ExactKey, VsGlsl, PsGlsl, Info, &SpirvKeys)) return true;
    return Job.CanonKey && LoadTranslation(Job.CanonKey, VsGlsl, PsGlsl, Info, &SpirvKeys);
}

static bool HasCompleteSpirvKeys(const TranslationSpirvKeys& Keys, uint32_t Rect) {
    return Keys.Valid && Keys.Vs.Size && Keys.Ps.Size && (!Rect || Keys.Gs.Size);
}

} // namespace AsyncJobDetail

bool RunAsyncCompileJob(const AsyncCompileJob& Job) {
    LinkerDetail::DemandCompileGuard Guard{&Job.Prog->DemandState};
    std::string VsGlsl, PsGlsl;
    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    TranslationSpirvKeys SpirvKeys{};
    if (AsyncJobDetail::LoadCachedTranslation(Job, VsGlsl, PsGlsl, Info, SpirvKeys)) {
        const bool HasGlsl = !VsGlsl.empty() && !PsGlsl.empty();
        const TranslationSpirvKeys* KeysPtr =
            AsyncJobDetail::HasCompleteSpirvKeys(SpirvKeys, Job.Rect) ? &SpirvKeys : nullptr;
        if ((HasGlsl || KeysPtr) && AsyncJobDetail::BuildAsyncJobProgram(Job, VsGlsl, PsGlsl, Info, KeysPtr, HasGlsl))
            return true;
        if (HasGlsl) return false;
    }
    if (!AsyncJobDetail::TranslateAsyncJob(Job, VsGlsl, PsGlsl, Info)) return false;
    return AsyncJobDetail::BuildAsyncJobProgram(Job, VsGlsl, PsGlsl, Info, nullptr, true);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
