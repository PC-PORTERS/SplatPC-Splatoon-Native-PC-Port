#include "Gx2/RenderApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace WarmDetail {
constexpr uint32_t WarmMagic = 0x4D574252u;
constexpr uint32_t WarmVersion = 1u;
constexpr uint32_t TagProgram = 1u;

struct WarmProgRec {
    uint64_t Key{0};
    uint32_t Rect{0};
    uint32_t Points{0};
};

std::mutex WarmMutex;
std::FILE* WarmFile{nullptr};
std::unordered_set<uint64_t> SeenPrograms;
bool Started{false};

static std::string WarmFilePath() {
    const std::string Dir = TranslationCacheDir();
    if (Dir.empty()) return {};
    char Buf[64];
    std::snprintf(Buf, sizeof(Buf), "/v2_c%d_warm.bin",
                  ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne ? 1 : 0);
    return Dir + Buf;
}
} // namespace WarmDetail

void WarmRecordProgram(uint64_t Key, uint32_t Rect, uint32_t Points) {
    std::lock_guard Lock(WarmDetail::WarmMutex);
    if (!WarmDetail::WarmFile || !Key || !WarmDetail::SeenPrograms.insert(Key).second) return;
    const WarmDetail::WarmProgRec Rec{Key, Rect, Points};
    const uint32_t Header[2] = {WarmDetail::TagProgram, sizeof(Rec)};
    std::fwrite(Header, 4, 2, WarmDetail::WarmFile);
    std::fwrite(&Rec, 1, sizeof(Rec), WarmDetail::WarmFile);
    std::fflush(WarmDetail::WarmFile);
}

void WarmRecordPipeline(const std::string&, const std::vector<uint8_t>&) {}

void WarmPoll() {}

void WarmStart(void (*Progress)(double)) {
    if (WarmDetail::Started) return;
    WarmDetail::Started = true;
    const std::string Path = WarmDetail::WarmFilePath();
    if (Path.empty()) return;

    std::vector<WarmDetail::WarmProgRec> Programs;
    std::unordered_set<uint64_t> SeenKeys;
    bool ValidFile = false;
    if (std::FILE* F = std::fopen(Path.c_str(), "rb")) {
        uint32_t Hdr[2]{};
        ValidFile =
            std::fread(Hdr, 4, 2, F) == 2 && Hdr[0] == WarmDetail::WarmMagic && Hdr[1] == WarmDetail::WarmVersion;
        if (ValidFile) {
            uint32_t RecHdr[2]{};
            while (std::fread(RecHdr, 4, 2, F) == 2) {
                if (RecHdr[0] == WarmDetail::TagProgram && RecHdr[1] == sizeof(WarmDetail::WarmProgRec)) {
                    WarmDetail::WarmProgRec Rec{};
                    if (std::fread(&Rec, 1, sizeof(Rec), F) == sizeof(Rec) && SeenKeys.insert(Rec.Key).second) {
                        WarmDetail::SeenPrograms.insert(Rec.Key);
                        Programs.push_back(Rec);
                    }
                } else {
                    std::fseek(F, long(RecHdr[1]), SEEK_CUR);
                }
            }
        }
        std::fclose(F);
    }

    if (!Programs.empty()) {
        std::atomic<size_t> Next{0};
        std::atomic<size_t> Done{0};
        const unsigned Workers = std::clamp(std::thread::hardware_concurrency(), 2u, 8u);
        std::vector<std::thread> Pool;
        for (unsigned W = 0; W < Workers; ++W) {
            Pool.emplace_back([&] {
                for (size_t I; (I = Next.fetch_add(1, std::memory_order_relaxed)) < Programs.size();) {
                    const auto& P = Programs[I];
                    std::string Vs, Ps;
                    std::array<R700TranslationInfo, 2> Info{};
                    if (LoadTranslation(P.Key, Vs, Ps, Info)) {
                        std::lock_guard Lock(WarmDetail::WarmMutex);
                        if (!FindCachedProgram(P.Key)) {
                            bool Reused = false;
                            if (Program* Prog =
                                    LinkProgram(Vs.c_str(), Ps.c_str(), Info, P.Rect, P.Points, false, Reused, true)) {
                                if (!Prog->WarmKey) Prog->WarmKey = P.Key;
                                StoreCachedProgram(P.Key, Prog);
                            }
                        }
                    }
                    Done.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        // Progress invokes Vulkan splash presentation, which must run only on this owner thread.
        while (Done.load(std::memory_order_relaxed) < Programs.size()) {
            if (Progress) Progress(double(Done.load(std::memory_order_relaxed)) / double(Programs.size()));
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        for (auto& T : Pool) T.join();
        Utils::TraceLog(Utils::LogLevel::Info, "warm", "Warmed %zu cached shader programs\n", Programs.size());
    }

    if (ValidFile) {
        WarmDetail::WarmFile = std::fopen(Path.c_str(), "ab");
    } else if (std::FILE* F = std::fopen(Path.c_str(), "wb")) {
        const uint32_t Hdr[2] = {WarmDetail::WarmMagic, WarmDetail::WarmVersion};
        std::fwrite(Hdr, 4, 2, F);
        WarmDetail::WarmFile = F;
    }
}

void ShutdownWarmup() {
    std::lock_guard Lock(WarmDetail::WarmMutex);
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
