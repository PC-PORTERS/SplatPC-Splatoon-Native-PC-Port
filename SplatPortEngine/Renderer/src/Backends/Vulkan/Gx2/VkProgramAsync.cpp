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

static Program* FindExistingCachedProgramLocked(const Renderer::Gx2::ShaderProgramKeys& Keys) {
    auto& Cache = LinkerDetail::ProgCache();
    if (const auto It = Cache.find(Keys.ExactKey); It != Cache.end() && It->second) return It->second;
    if (Keys.CanonKey) {
        if (const auto It = Cache.find(Keys.CanonKey); It != Cache.end() && It->second) {
            Cache[Keys.ExactKey] = It->second;
            return It->second;
        }
    }
    return nullptr;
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
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        if (Program* Hit = AsyncDetail::FindExistingCachedProgramLocked(Keys)) {
            OutReused = true;
            return Hit;
        }
    }

    AsyncCompileJob Job{nullptr,
                        Keys.ExactKey,
                        Keys.CanonKey,
                        Rect,
                        Points,
                        S.CurVsAttribs,
                        ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne,
                        Vs.Address,
                        Ps.Address,
                        std::vector<uint8_t>(Mem + Vs.Address, Mem + Vs.Address + Vs.Size),
                        std::vector<uint8_t>(Mem + Ps.Address, Mem + Ps.Address + Ps.Size),
                        std::vector<Renderer::Gx2::R700FetchAttribute>(Attrs.begin(), Attrs.end()),
                        AsyncDetail::GetRegisterSnapshot(S)};

    std::lock_guard Lock(LinkerDetail::LinkerMutex());
    if (Program* Hit = AsyncDetail::FindExistingCachedProgramLocked(Keys)) {
        OutReused = true;
        return Hit;
    }

    auto Owned = std::make_unique<Program>();
    Program* Prog = Owned.get();
    Prog->Id = LinkerDetail::NextProgramId()++;
    Prog->WarmKey = Keys.ExactKey;
    Prog->Rect = Rect;
    Prog->Points = (Points != 0u);
    Prog->AsyncAttempted = true;
    LinkerDetail::MarkDemandCompile(Prog->DemandState);
    ++Counters().UniformLookups;
    ++Counters().ProgramsLinked;

    Job.Prog = Prog;
    LinkerDetail::OwnedPrograms().push_back(std::move(Owned));
    LinkerDetail::ProgCache()[Keys.ExactKey] = Prog;
    if (Keys.CanonKey) LinkerDetail::ProgCache()[Keys.CanonKey] = Prog;
    Prog->Compiled = LinkerDetail::GetQueue().Post([Job = std::move(Job)]() { return RunAsyncCompileJob(Job); }, false);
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
