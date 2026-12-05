#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/ShaderProgram.hpp"
#include "MemoryLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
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
void RecordProgramMemo(const RenderState& S, const uint8_t* Mem, uint32_t VsAddr, uint32_t VsSize, uint32_t PsAddr,
                       uint32_t PsSize, uint64_t FetchRev, uint32_t Rect, uint32_t Points,
                       const ShaderProgramKeys& Keys, Program* Prog);
void ResetProgramKeyMemo();

static Program* EnsureProgramCompiled(Program* Prog) {
    if (!Prog) return nullptr;
    if (!Prog->Compiled.Ready()) {
        if (!Prog->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); })) return nullptr;
    }
    return Prog;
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

Program* LinkProgram(const char* VsGlsl, const char* PsGlsl, const std::array<R700TranslationInfo, 2>& Info,
                     uint32_t Rect, uint32_t Points, bool CountStats, bool& OutReused, bool Background) {
    OutReused = false;
    if (!VsGlsl || !*VsGlsl || !PsGlsl || !*PsGlsl) return nullptr;
    auto Mix = [](uint64_t& Acc, uint64_t Val) { Acc ^= Val + Utils::GoldenRatio64 + (Acc << 6) + (Acc >> 2); };
    uint64_t H = Utils::HashBytes(VsGlsl, std::strlen(VsGlsl));
    Mix(H, Utils::HashBytes(PsGlsl, std::strlen(PsGlsl)));
    Mix(H, (uint64_t(Rect) << 32) | Points);
    for (const auto& Stage : Info) {
        Mix(H, (uint64_t(Stage.UniformMode) << 16) | Stage.RegisterCount);
        Mix(H, (uint64_t(Stage.StreamoutMask) << 32) | Stage.Vk.PixelOutputs);
        for (const auto& Entry : Stage.Remapped) {
            const uint32_t Words[] = {Entry.IsRegister, Entry.Bank, Entry.Index, Entry.MappedIndex};
            Mix(H, Utils::HashBytes(Words, sizeof(Words)));
        }
        Mix(H, Utils::HashBytes(Stage.AttributeLocations.data(), sizeof(Stage.AttributeLocations)));
        Mix(H, Utils::HashBytes(Stage.BufferBindings.data(), sizeof(Stage.BufferBindings)));
        Mix(H, Utils::HashBytes(Stage.TextureCompare.data(), Stage.TextureCompare.size()));
    }

    // Keep the miss path under lock so entries are fully built before reuse.
    Program* LinkedPtr = nullptr;
    {
        std::lock_guard Lock(LinkerDetail::LinkerMutex());
        auto& Linked = LinkerDetail::ProgramsBySource()[H];
        if (Linked != nullptr) {
            OutReused = true;
            LinkedPtr = Linked.get();
        } else {
            Linked = std::make_unique<Program>();
            auto& P = *Linked;
            P.Id = LinkerDetail::NextProgramId()++;
            P.Info = Info;
            P.VsSource = VsGlsl;
            P.PsSource = PsGlsl;
            P.Rect = Rect;
            P.Points = (Points != 0u);
            if (Rect) P.GsSource = BuildRectGeometryShader(VsGlsl, Rect == 2u);
            ++Counters().UniformLookups;
            P.Compiled = LinkerDetail::GetQueue().Post(
                [Prog = &P, Background] {
                    std::future<VkShaderModule> Pixel;
                    if (!Background) {
                        Pixel = std::async(std::launch::async, [Prog] {
                            return ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                                VK_SHADER_STAGE_FRAGMENT_BIT, Prog->PsSource);
                        });
                    }
                    Prog->Vs = ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(VK_SHADER_STAGE_VERTEX_BIT,
                                                                                            Prog->VsSource);
                    if (Prog->Rect)
                        Prog->Gs = ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                            VK_SHADER_STAGE_GEOMETRY_BIT, Prog->GsSource);
                    const VkShaderModule Ps = Pixel.valid()
                                                  ? Pixel.get()
                                                  : ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                                                        VK_SHADER_STAGE_FRAGMENT_BIT, Prog->PsSource);
                    Prog->Valid =
                        Prog->Vs && Ps && (!Prog->Rect || Prog->Gs) && LinkerDetail::CreateProgramLayouts(*Prog);
                    if (!Prog->Valid) {
                        Utils::TraceLog(
                            Utils::LogLevel::Warning, "vkdbg", "LinkInvalid id=%u vs=%d ps=%d rect=%u gs=%d", Prog->Id,
                            Prog->Vs != VK_NULL_HANDLE, Ps != VK_NULL_HANDLE, Prog->Rect, Prog->Gs != VK_NULL_HANDLE);
                    }
                    return Prog->Valid;
                },
                Background);
            LinkedPtr = &P;
        }
    }
    if (CountStats) ++(OutReused ? Counters().ProgramsReused : Counters().ProgramsLinked);
    if (!Background && !LinkedPtr->Compiled.Ready()) {
        if (!LinkedPtr->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); })) return nullptr;
    }
    return LinkedPtr;
}

static ShaderProgramInfo ActiveShaderProgram(RenderState& S, uint8_t* Mem, bool Pixel) {
    if (Pixel ? S.PsFromRegs : S.VsFromRegs) {
        const uint32_t Start = Pixel ? 0xA210u : 0xA216u;
        ShaderProgramInfo P{};
        P.Address = S.Regs[Start] << 8;
        P.Size = S.Regs[Start + 1u] << 3;
        if (!P.Address || !P.Size || !MemoryAccessible(Mem, P.Address, P.Size)) return {};
        return P;
    }
    const uint32_t Descriptor = Pixel ? S.CurPs : S.CurVs;
    if (!Descriptor) return {};
    auto& Cached = Pixel ? S.CurPsInfo : S.CurVsInfo;
    if (!Cached) Cached = ReadShaderProgramInfo({Mem, Common::MemoryLayout::ArenaEnd}, Descriptor, Pixel);
    return Cached;
}

Program* ResolveActiveProgram(uint8_t* Mem) {
    PerfScope Scope(PerfSlot::Shader);
    auto& S = State();
    const uint32_t Prim = S.Regs[0x2256u] & 31u;
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    if (Program* Quick = TryQuickProgramHit(S, Mem, Prim, Epoch)) return EnsureProgramCompiled(Quick);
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
    const std::span<const R700FetchAttribute> Attrs =
        Fs ? std::span<const R700FetchAttribute>(Fs->Attributes) : std::span<const R700FetchAttribute>{};
    const uint64_t FetchRev = Fs ? Fs->Revision : 0u;
    const uint32_t Rect = (Prim == 0x11u) ? 1u : ((Prim == 0x13u || Prim == 0x14u) ? 2u : 0u);
    const uint32_t Points = (Prim == 0x01u) ? 1u : 0u;

    auto Finish = [&](Program* P, const char* Tag) -> Program* {
        Program* Out = EnsureProgramCompiled(P);
        if (Out)
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
        else
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(Tag, Vs.Address, Ps.Address, P->Id,
                                                                            P->Valid ? 1u : 0u);
        return Out;
    };

    uint64_t MemoKey = 0u;
    if (Program* FastHit =
            TryResolveProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, MemoKey)) {
        return Finish(FastHit, "ensure_fast");
    }

    const auto Keys = ComputeShaderKeys({Mem + Vs.Address, Vs.Size}, {Mem + Ps.Address, Ps.Size}, S.Regs, Attrs,
                                        S.CurVsAttribs, Rect, Points);
    if (Program* Hit = LookupProgramMru(Keys.ExactKey)) {
        RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Hit);
        return Finish(Hit, "ensure_exact");
    }
    if (Program* CachedCanon = FindCachedProgram(Keys.CanonKey)) {
        if (Program* Hit = Finish(CachedCanon, "ensure_canon")) {
            StoreCachedProgram(Keys.ExactKey, Hit);
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Hit);
            return Hit;
        }
        return nullptr;
    }

    std::string VsGlsl, PsGlsl;
    std::array<R700TranslationInfo, 2> Info{};
    if (!LoadTranslation(Keys.ExactKey, VsGlsl, PsGlsl, Info) &&
        !LoadTranslation(Keys.CanonKey, VsGlsl, PsGlsl, Info)) {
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
    }
    if (VsGlsl.empty() || PsGlsl.empty()) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteProgramFail(
            "empty_cached", Vs.Address, Ps.Address, uint32_t(VsGlsl.size()), uint32_t(PsGlsl.size()));
        return nullptr;
    }

    bool Reused = false;
    Program* Prog = LinkProgram(VsGlsl.c_str(), PsGlsl.c_str(), Info, Rect, Points, true, Reused, false);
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
    if (Program* Out = EnsureProgramCompiled(Prog)) {
        StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
        return Out;
    }
    return Prog;
}

void ShutdownLinkerAndQueues() {
    ResetProgramKeyMemo();
    LinkerDetail::QueueSlot().reset();
    LinkerDetail::ProgCache().clear();
    LinkerDetail::ProgramsBySource().clear();
    LinkerDetail::ProgramLayoutCache().clear();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
