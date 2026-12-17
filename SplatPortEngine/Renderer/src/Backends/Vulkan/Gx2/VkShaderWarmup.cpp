#include "Gx2/RenderApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkProgramAsync.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/Gx2/VkShaderWarmupTypes.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace WarmDetail {

std::mutex WarmMutex;
std::FILE* WarmFile{nullptr};
std::unordered_set<uint64_t> SeenPrograms;
std::unordered_set<uint64_t> SeenPipelines;
std::vector<WarmPipeRec> PendingPipelines;
std::atomic<bool> HasPending{false};
bool Started{false};
std::thread WarmThread;
uint32_t PendingWrites{0};

static std::string WarmFilePath() {
    const std::string Dir = TranslationCacheDir();
    if (Dir.empty()) return {};
    char Buf[64];
    std::snprintf(Buf, sizeof(Buf), "/v4_c%d_warm.bin",
                  ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne ? 1 : 0);
    return Dir + Buf;
}

static bool FormatsSupported(const WarmPipeRec& W) {
    for (VkFormat F : W.Colors) {
        if (F != VK_FORMAT_UNDEFINED &&
            !::SplatPortEngine::Renderer::Vulkan::FormatSupports(F, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
            return false;
    }
    return W.Depth == VK_FORMAT_UNDEFINED ||
           ::SplatPortEngine::Renderer::Vulkan::FormatSupports(W.Depth, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
}

static void AppendRecord(uint32_t Tag, const void* Data, uint32_t Size) {
    const uint32_t Header[2] = {Tag, Size};
    std::fwrite(Header, 4, 2, WarmFile);
    std::fwrite(Data, 1, Size, WarmFile);
    if (++PendingWrites >= 64u) {
        std::fflush(WarmFile);
        PendingWrites = 0u;
    }
}

static void FlushRecords() {
    if (WarmFile && PendingWrites) {
        std::fflush(WarmFile);
        PendingWrites = 0u;
    }
}
} // namespace WarmDetail

void WarmRecordProgram(uint64_t Key, uint32_t Rect, uint32_t Points) {
    std::lock_guard Lock(WarmDetail::WarmMutex);
    if (!WarmDetail::WarmFile || !Key || !WarmDetail::SeenPrograms.insert(Key).second) return;
    const WarmDetail::WarmProgRec Rec{Key, Rect, Points};
    WarmDetail::AppendRecord(WarmDetail::TagProgram, &Rec, sizeof(Rec));
}

void WarmRecordPipeline(const WarmPipelineSpec& Spec) {
    std::lock_guard Lock(WarmDetail::WarmMutex);
    if (!WarmDetail::WarmFile || !Spec.Prog || !Spec.Prog->WarmKey || Spec.InputCount > 32u) return;
    const WarmDetail::WarmPipeRec Rec{Spec.Prog->WarmKey,
                                      Spec.Topology,
                                      Spec.PsUintMask,
                                      Spec.PsSintMask,
                                      Spec.Colors,
                                      Spec.Depth,
                                      uint8_t(Spec.Stencil ? 1u : 0u),
                                      uint8_t(Spec.Sw.Discard ? 1u : 0u),
                                      uint8_t(Spec.Sw.HalfZ ? 1u : 0u),
                                      uint8_t(Spec.Sw.ZClip ? 1u : 0u),
                                      Spec.Sw.LogicOp,
                                      static_cast<uint8_t>(Spec.InputCount),
                                      Spec.InputAttrs,
                                      Spec.Blend};
    if (!WarmDetail::SeenPipelines.insert(Utils::HashBytes(&Rec, sizeof(Rec))).second) return;
    WarmDetail::AppendRecord(WarmDetail::TagPipeline, &Rec, sizeof(Rec));
}

void WarmPoll() {
    if (!WarmDetail::HasPending.load(std::memory_order_acquire)) return;
    std::vector<WarmPipelineSpec> Ready;
    {
        std::lock_guard Lock(WarmDetail::WarmMutex);
        for (auto It = WarmDetail::PendingPipelines.begin(); It != WarmDetail::PendingPipelines.end();) {
            const auto& W = *It;
            Program* Prog = FindCachedProgram(W.ProgramKey);
            if (!Prog || !WarmDetail::FormatsSupported(W)) {
                It = WarmDetail::PendingPipelines.erase(It);
                continue;
            }
            if (!Prog->Compiled.Ready()) {
                ++It;
                continue;
            }
            const bool Ok = Prog->Compiled.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); });
            if (Ok) {
                Ready.push_back(WarmPipelineSpec{Prog,
                                                 W.Topology,
                                                 W.Colors,
                                                 W.Blend,
                                                 W.Depth,
                                                 W.Stencil != 0,
                                                 W.PsUintMask,
                                                 W.PsSintMask,
                                                 W.InputCount,
                                                 W.Attrs,
                                                 {W.Discard != 0, W.HalfZ != 0, W.ZClip != 0, W.LogicOp}});
            }
            It = WarmDetail::PendingPipelines.erase(It);
        }
        WarmDetail::HasPending.store(!WarmDetail::PendingPipelines.empty(), std::memory_order_release);
    }
    for (const auto& Spec : Ready) EnqueueWarmPipeline(Spec);
}

static bool ParseWarmFile(std::vector<WarmDetail::WarmProgRec>& OutPrograms) {
    OutPrograms.clear();
    const std::string Path = WarmDetail::WarmFilePath();
    if (Path.empty()) return false;

    std::unordered_set<uint64_t> SeenKeys;
    bool ValidFile = false;
    if (std::FILE* F = std::fopen(Path.c_str(), "rb")) {
        uint32_t Hdr[2]{};
        ValidFile =
            std::fread(Hdr, 4, 2, F) == 2 && Hdr[0] == WarmDetail::WarmMagic && Hdr[1] == WarmDetail::WarmVersion;
        if (ValidFile) {
            uint32_t RecHdr[2]{};
            while (std::fread(RecHdr, 4, 2, F) == 2 && RecHdr[1] <= (1u << 20)) {
                if (RecHdr[0] == WarmDetail::TagProgram && RecHdr[1] == sizeof(WarmDetail::WarmProgRec)) {
                    WarmDetail::WarmProgRec Rec{};
                    if (std::fread(&Rec, 1, sizeof(Rec), F) == sizeof(Rec) && SeenKeys.insert(Rec.Key).second) {
                        WarmDetail::SeenPrograms.insert(Rec.Key);
                        OutPrograms.push_back(Rec);
                    }
                } else if (RecHdr[0] == WarmDetail::TagPipeline && RecHdr[1] == sizeof(WarmDetail::WarmPipeRec)) {
                    WarmDetail::WarmPipeRec Rec{};
                    if (std::fread(&Rec, 1, sizeof(Rec), F) != sizeof(Rec)) break;
                    if (WarmDetail::SeenPipelines.insert(Utils::HashBytes(&Rec, sizeof(Rec))).second)
                        WarmDetail::PendingPipelines.push_back(Rec);
                } else {
                    std::fseek(F, long(RecHdr[1]), SEEK_CUR);
                }
            }
        }
        std::fclose(F);
    }
    WarmDetail::HasPending.store(!WarmDetail::PendingPipelines.empty(), std::memory_order_release);
    return ValidFile;
}

// 0 means auto: prelink only the programs that warm pipeline records need.
static size_t WarmProgramBudgetOverride() {
    static const size_t Budget = [] {
        if (Utils::GetEnvFlag("SPLATPORT_WARM_ALL", false)) return SIZE_MAX;
        const std::string Raw = Utils::GetEnv("SPLATPORT_WARM_PROGRAMS");
        if (!Raw.empty()) {
            char* End = nullptr;
            const unsigned long Parsed = std::strtoul(Raw.c_str(), &End, 10);
            if (End != Raw.c_str()) return static_cast<size_t>(std::min<unsigned long>(Parsed, 1u << 20));
        }
        return size_t(0);
    }();
    return Budget;
}

static constexpr size_t WarmSpeculativePrograms = 512u;
static constexpr size_t WarmAutoProgramCap = 8192u;

static void ApplyWarmBudget(std::vector<WarmDetail::WarmProgRec>& Programs) {
    std::unordered_set<uint64_t> Needed;
    Needed.reserve(WarmDetail::PendingPipelines.size() * 2u + 1u);
    for (const auto& W : WarmDetail::PendingPipelines) Needed.insert(W.ProgramKey);

    const size_t Override = WarmProgramBudgetOverride();
    size_t Budget = Override;
    if (Override == 0u)
        Budget = Needed.empty() ? WarmSpeculativePrograms
                                : std::clamp(Needed.size(), WarmSpeculativePrograms, WarmAutoProgramCap);
    if (Programs.size() <= Budget) return;

    std::stable_partition(Programs.begin(), Programs.end(),
                          [&](const WarmDetail::WarmProgRec& P) { return Needed.count(P.Key) != 0u; });
    const size_t Total = Programs.size();
    Programs.resize(Budget);
    Utils::TraceLog(Utils::LogLevel::Info, "warm",
                    "Warmup capped to %zu/%zu programs keeping %zu pipeline-linked ones (SPLATPORT_WARM_ALL=1 preloads "
                    "all, SPLATPORT_WARM_PROGRAMS=N tunes the cap)",
                    Budget, Total, Needed.size());
}

static void OpenWarmFileForAppend(bool ValidFile) {
    const std::string Path = WarmDetail::WarmFilePath();
    if (Path.empty()) return;
    if (ValidFile) {
        WarmDetail::WarmFile = std::fopen(Path.c_str(), "ab");
    } else if (std::FILE* F = std::fopen(Path.c_str(), "wb")) {
        const uint32_t Hdr[2] = {WarmDetail::WarmMagic, WarmDetail::WarmVersion};
        std::fwrite(Hdr, 4, 2, F);
        WarmDetail::WarmFile = F;
    }
}

static void LinkProgramList(std::vector<WarmDetail::WarmProgRec> Programs, std::atomic<size_t>* Done) {
    const unsigned Workers = std::clamp(std::thread::hardware_concurrency(), 2u, 12u);
    std::atomic<size_t> Next{0};
    std::vector<std::thread> Pool;
    for (unsigned W = 0; W < Workers; ++W) {
        Pool.emplace_back([&] {
            for (size_t I; (I = Next.fetch_add(1, std::memory_order_relaxed)) < Programs.size();) {
                const auto& P = Programs[I];
                std::string Vs, Ps;
                std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
                TranslationSpirvKeys SpirvKeys{};
                if (LoadTranslation(P.Key, Vs, Ps, Info, &SpirvKeys) && !FindCachedProgram(P.Key)) {
                    bool Reused = false;
                    if (Program* Prog = LinkProgram(Vs.c_str(), Ps.c_str(), Info, P.Rect, P.Points, false, Reused, true,
                                                    &SpirvKeys)) {
                        if (!Prog->WarmKey) Prog->WarmKey = P.Key;
                        (void)StoreCachedProgramIfAbsent(P.Key, Prog);
                    }
                }
                if (Done) Done->fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& T : Pool) T.join();
}

void WarmStart(void (*Progress)(double)) {
    {
        std::lock_guard Lock(WarmDetail::WarmMutex);
        if (WarmDetail::Started) return;
        WarmDetail::Started = true;
    }
    // First-frame call from the render thread: parse quickly, then warm the cached programs on a background
    // thread so the game starts rendering immediately. WarmPoll (called each presented frame) promotes the
    // ready programs to pipelines as they complete.
    if (Progress == nullptr) {
        std::vector<WarmDetail::WarmProgRec> Programs;
        const bool ValidFile = ParseWarmFile(Programs);
        OpenWarmFileForAppend(ValidFile);
        ApplyWarmBudget(Programs);
        if (Programs.empty()) return;
        WarmDetail::WarmThread = std::thread([Programs = std::move(Programs)]() mutable {
            (void)::SplatPortEngine::Renderer::Vulkan::GetPipelineCache();
            LinkProgramList(std::move(Programs), nullptr);
        });
        return;
    }

    std::vector<WarmDetail::WarmProgRec> Programs;
    const bool ValidFile = ParseWarmFile(Programs);
    ApplyWarmBudget(Programs);
    if (!Programs.empty()) {
        const size_t Total = Programs.size();
        std::atomic<size_t> Done{0};
        std::thread Linker(
            [Programs = std::move(Programs), &Done]() mutable { LinkProgramList(std::move(Programs), &Done); });
        // Progress invokes Vulkan splash presentation, which must run only on this owner thread.
        while (Done.load(std::memory_order_relaxed) < Total) {
            WarmPoll();
            Progress(double(Done.load(std::memory_order_relaxed)) / double(Total));
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        Linker.join();
        WarmPoll();
        Utils::TraceLog(Utils::LogLevel::Info, "warm", "Warmed %zu programs and queued %zu pipelines\n", Total,
                        WarmDetail::SeenPipelines.size());
    }

    OpenWarmFileForAppend(ValidFile);
}

void ShutdownWarmup() {
    if (WarmDetail::WarmThread.joinable()) WarmDetail::WarmThread.join();
    std::lock_guard Lock(WarmDetail::WarmMutex);
    WarmDetail::FlushRecords();
    WarmDetail::PendingPipelines.clear();
    WarmDetail::SeenPrograms.clear();
    WarmDetail::SeenPipelines.clear();
    WarmDetail::HasPending.store(false, std::memory_order_release);
    if (WarmDetail::WarmFile) {
        std::fclose(WarmDetail::WarmFile);
        WarmDetail::WarmFile = nullptr;
    }
    WarmDetail::Started = false;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void StartupWarmup(void (*Progress)(double)) {
    if (Progress) Progress(0.05);
    Internal::WarmStart(Progress);
    if (Progress) Progress(1.0);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
