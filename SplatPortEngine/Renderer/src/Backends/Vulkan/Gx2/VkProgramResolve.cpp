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
                       const Renderer::Gx2::ShaderProgramKeys& Keys, Program* Prog);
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

Program* LinkProgram(const char* VsGlsl, const char* PsGlsl,
                     const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect, uint32_t Points,
                     bool CountStats, bool& OutReused, bool Background, const TranslationSpirvKeys* SpirvKeys) {
    OutReused = false;
    const bool HasGlsl = (VsGlsl && *VsGlsl && PsGlsl && *PsGlsl);
    const bool HasSpirv = (SpirvKeys && SpirvKeys->Valid && SpirvKeys->Vs.Size != 0u && SpirvKeys->Ps.Size != 0u &&
                           (!Rect || SpirvKeys->Gs.Size != 0u));
    if (!HasGlsl && !HasSpirv) return nullptr;
    auto Mix = [](uint64_t& Acc, uint64_t Val) { Acc = Utils::HashCombine64(Acc, Val); };
    uint64_t H = 0u;
    if (HasGlsl) {
        H = Utils::HashBytes(VsGlsl, std::strlen(VsGlsl));
        Mix(H, Utils::HashBytes(PsGlsl, std::strlen(PsGlsl)));
    } else {
        auto MixKey = [&](const ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey& K) {
            Mix(H, K.A);
            Mix(H, K.B);
            Mix(H, K.Size);
            Mix(H, K.Stage);
        };
        MixKey(SpirvKeys->Vs);
        MixKey(SpirvKeys->Ps);
        if (Rect) MixKey(SpirvKeys->Gs);
    }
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
            ++Counters().UniformLookups;
            P.Compiled = LinkerDetail::GetQueue().Post(
                [Prog = &P, Background] {
                    auto LoadStage = [](VkShaderStageFlagBits Stage, const std::string& Source,
                                        const ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey& Key) {
                        return !Source.empty()
                                   ? ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(Stage, Source)
                                   : ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModuleByKey(Key);
                    };
                    std::future<VkShaderModule> Pixel;
                    if (!Background) {
                        Pixel = std::async(std::launch::async, [Prog, LoadStage] {
                            return LoadStage(VK_SHADER_STAGE_FRAGMENT_BIT, Prog->PsSource, Prog->PsKey);
                        });
                    }
                    Prog->Vs = LoadStage(VK_SHADER_STAGE_VERTEX_BIT, Prog->VsSource, Prog->VsKey);
                    if (Prog->Rect) Prog->Gs = LoadStage(VK_SHADER_STAGE_GEOMETRY_BIT, Prog->GsSource, Prog->GsKey);
                    Prog->Ps = Pixel.valid() ? Pixel.get()
                                             : LoadStage(VK_SHADER_STAGE_FRAGMENT_BIT, Prog->PsSource, Prog->PsKey);
                    Prog->Valid =
                        Prog->Vs && Prog->Ps && (!Prog->Rect || Prog->Gs) && LinkerDetail::CreateProgramLayouts(*Prog);
                    if (!Prog->Valid && !Prog->VsSource.empty()) {
                        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg",
                                        "LinkInvalid id=%u vs=%d ps=%d rect=%u gs=%d", Prog->Id,
                                        Prog->Vs != VK_NULL_HANDLE, Prog->Ps != VK_NULL_HANDLE, Prog->Rect,
                                        Prog->Gs != VK_NULL_HANDLE);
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
    const std::span<const Renderer::Gx2::R700FetchAttribute> Attrs =
        Fs ? std::span<const Renderer::Gx2::R700FetchAttribute>(Fs->Attributes)
           : std::span<const Renderer::Gx2::R700FetchAttribute>{};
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
        if (Program* Out = EnsureProgramCompiled(FastHit)) {
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        if (!FastHit->VsSource.empty()) return Finish(FastHit, "ensure_fast");
    }

    const auto Keys = Renderer::Gx2::ComputeShaderKeys({Mem + Vs.Address, Vs.Size}, {Mem + Ps.Address, Ps.Size}, S.Regs,
                                                       Attrs, S.CurVsAttribs, Rect, Points);
    if (Program* Hit = LookupProgramMru(Keys.ExactKey)) {
        if (Program* Out = EnsureProgramCompiled(Hit)) {
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Out);
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
            return Out;
        }
        if (!Hit->VsSource.empty()) return Finish(Hit, "ensure_exact");
    }
    if (Program* CachedCanon = FindCachedProgram(Keys.CanonKey)) {
        if (Program* Hit = EnsureProgramCompiled(CachedCanon)) {
            StoreCachedProgram(Keys.ExactKey, Hit);
            RecordProgramMemo(S, Mem, Vs.Address, Vs.Size, Ps.Address, Ps.Size, FetchRev, Rect, Points, Keys, Hit);
            StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Hit);
            return Hit;
        }
        if (!CachedCanon->VsSource.empty()) return Finish(CachedCanon, "ensure_canon");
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
    if (Program* Out = EnsureProgramCompiled(Prog)) {
        StoreQuickProgramHit(S, Mem, Prim, Vs.Address, Vs.Size, Ps.Address, Ps.Size, Epoch, Out);
        return Out;
    }
    return Prog;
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
    LinkerDetail::QueueSlot().reset();
    LinkerDetail::ProgCache().clear();
    LinkerDetail::ProgramsBySource().clear();
    LinkerDetail::ProgramLayoutCache().clear();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
