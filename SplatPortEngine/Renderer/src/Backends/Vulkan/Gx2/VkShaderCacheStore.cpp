#include "Gx2/RenderApi.hpp"
#include "Gx2/TranslationBlob.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace ShaderStoreDetail {

// Translations cached before the decompiler fixes: an undeclared cube map index or a vertex output declared twice.
static bool TranslationPredatesFixes(const std::string& Text) {
    for (size_t At = Text.find("cubeMapArrayIndex"); At != std::string::npos;
         At = Text.find("cubeMapArrayIndex", At + 1)) {
        size_t End = At + 17;
        while (End < Text.size() && Text[End] >= '0' && Text[End] <= '9') ++End;
        const std::string Declaration = "float " + Text.substr(At, End - At) + " ";
        if (Text.find(Declaration) == std::string::npos) return true;
    }
    std::vector<std::string> Outputs;
    for (size_t At = Text.find("out vec4 passParameterSem"); At != std::string::npos;
         At = Text.find("out vec4 passParameterSem", At + 1)) {
        const size_t End = Text.find(';', At);
        if (End == std::string::npos) break;
        std::string Name = Text.substr(At, End - At);
        if (std::find(Outputs.begin(), Outputs.end(), Name) != Outputs.end()) return true;
        Outputs.push_back(std::move(Name));
    }
    return false;
}

std::mutex WriterMutex;
std::condition_variable WriterReady;
std::condition_variable WriterIdle;
std::deque<std::pair<std::string, std::vector<uint8_t>>> WriterQueue;
bool WriterRunning{false};
bool WriterBusy{false};
std::thread WriterThread;

static std::string CacheFilePath(const std::string& Dir, uint64_t Key) {
    char Buf[64];
    std::snprintf(Buf, sizeof(Buf), "/v4_c%d_%016llx.tl",
                  ::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne ? 1 : 0,
                  static_cast<unsigned long long>(Key));
    return Dir + Buf;
}

static void EnsureWriterThread() {
    if (WriterRunning) return;
    WriterRunning = true;
    WriterThread = std::thread([] {
        while (true) {
            std::pair<std::string, std::vector<uint8_t>> Job;
            {
                std::unique_lock Lock(WriterMutex);
                WriterBusy = false;
                WriterIdle.notify_all();
                WriterReady.wait(Lock, [] { return !WriterQueue.empty() || !WriterRunning; });
                if (!WriterRunning && WriterQueue.empty()) break;
                Job = std::move(WriterQueue.front());
                WriterQueue.pop_front();
                WriterBusy = true;
            }
            const std::string Tmp = Job.first + ".tmp";
            std::FILE* F = std::fopen(Tmp.c_str(), "wb");
            if (!F) continue;
            bool Ok = std::fwrite(Job.second.data(), 1, Job.second.size(), F) == Job.second.size();
            Ok = (std::fclose(F) == 0) && Ok;
            std::error_code Ec;
            if (Ok) std::filesystem::rename(Tmp, Job.first, Ec);
            if (!Ok || Ec) std::filesystem::remove(Tmp, Ec);
        }
    });
}

} // namespace ShaderStoreDetail

std::string TranslationCacheDir() {
    const std::string& Base = ::SplatPortEngine::Renderer::Vulkan::GetShaderCacheDir();
    if (Base.empty()) return {};
    static std::mutex DirMutex;
    static std::string CachedBase;
    static std::string CachedDir;
    std::lock_guard Lock(DirMutex);
    if (!CachedDir.empty() && CachedBase == Base) return CachedDir;
    const std::string Dir = Base + "/translated";
    std::error_code Ec;
    std::filesystem::create_directories(Dir, Ec);
    if (Ec) return {};
    CachedBase = Base;
    CachedDir = Dir;
    return CachedDir;
}

bool LoadTranslation(uint64_t Key, std::string& OutVs, std::string& OutPs, std::array<R700TranslationInfo, 2>& OutInfo,
                     TranslationSpirvKeys* OutSpirvKeys) {
    if (OutSpirvKeys) *OutSpirvKeys = {};
    const std::string Dir = TranslationCacheDir();
    if (Dir.empty()) return false;
    std::FILE* F = std::fopen(ShaderStoreDetail::CacheFilePath(Dir, Key).c_str(), "rb");
    if (!F) return false;

    std::vector<uint8_t> Bytes;
    if (std::fseek(F, 0, SEEK_END) != 0) {
        std::fclose(F);
        return false;
    }
    const long Size = std::ftell(F);
    if (Size <= 0 || Size > (64 << 20) || std::fseek(F, 0, SEEK_SET) != 0) {
        std::fclose(F);
        return false;
    }
    Bytes.resize(static_cast<size_t>(Size));
    const bool ReadOk = std::fread(Bytes.data(), 1, Bytes.size(), F) == Bytes.size();
    std::fclose(F);
    if (!ReadOk) return false;

    ::SplatPortEngine::Renderer::Gx2::TranslationBlobData Blob;
    if (!::SplatPortEngine::Renderer::Gx2::ParseTranslationBlob(Bytes, Key, false, Blob)) return false;

    if (Blob.IsSpirvOnly()) {
        if (!Blob.SpirvKeys[0].IsValid() || !Blob.SpirvKeys[1].IsValid()) return false;
        OutVs.clear();
        OutPs.clear();
        OutInfo = std::move(Blob.Info);
        if (OutSpirvKeys) {
            auto ToVkKey = [](const ::SplatPortEngine::Renderer::Gx2::SpirvStageKey& S) {
                return ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey{S.A, S.B, S.Size, S.Stage};
            };
            OutSpirvKeys->Valid = true;
            OutSpirvKeys->Vs = ToVkKey(Blob.SpirvKeys[0]);
            OutSpirvKeys->Ps = ToVkKey(Blob.SpirvKeys[1]);
            OutSpirvKeys->Gs = ToVkKey(Blob.SpirvKeys[2]);
        }
        return true;
    }

    if (ShaderStoreDetail::TranslationPredatesFixes(Blob.VsGlsl) ||
        ShaderStoreDetail::TranslationPredatesFixes(Blob.PsGlsl)) {
        return false;
    }
    OutVs = std::move(Blob.VsGlsl);
    OutPs = std::move(Blob.PsGlsl);
    OutInfo = std::move(Blob.Info);
    return true;
}

void StoreTranslation(uint64_t Key, const std::string& Vs, const std::string& Ps,
                      const std::array<R700TranslationInfo, 2>& Info, uint64_t CanonKey) {
    (void)CanonKey;
    if (Vs.empty() || Ps.empty()) return;
    const std::string Dir = TranslationCacheDir();
    if (Dir.empty()) return;

    std::vector<uint8_t> Out = ::SplatPortEngine::Renderer::Gx2::SerializeTranslationBlobGlsl(Key, Vs, Ps, Info);

    std::lock_guard Lock(ShaderStoreDetail::WriterMutex);
    ShaderStoreDetail::EnsureWriterThread();
    if (ShaderStoreDetail::WriterQueue.size() < 65536u) {
        ShaderStoreDetail::WriterQueue.emplace_back(ShaderStoreDetail::CacheFilePath(Dir, Key), std::move(Out));
    }
    ShaderStoreDetail::WriterReady.notify_one();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void WaitCacheWrites(uint32_t TimeoutMs) {
    using namespace Internal::ShaderStoreDetail;
    std::unique_lock Lock(WriterMutex);
    WriterIdle.wait_for(Lock, std::chrono::milliseconds(TimeoutMs), [] { return WriterQueue.empty() && !WriterBusy; });
    if (WriterRunning) {
        WriterRunning = false;
        Lock.unlock();
        WriterReady.notify_all();
        if (WriterThread.joinable()) WriterThread.join();
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
