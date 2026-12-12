#pragma once

#include "Gx2/R700Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/TranslationBlob.hpp"
#include "TypesRecords.hpp"
#include "Utils/Binary.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace SplatPortEngine::Tools::CachePrepare {

inline constexpr uint32_t TranslationMagic = Renderer::Gx2::TranslationMagic;
inline constexpr uint32_t TranslationVersion = Renderer::Gx2::TranslationVersionGlsl;
inline constexpr uint32_t TranslationPackMagic = 0x50544252u; // "RBTP"
inline constexpr uint32_t TranslationPackVersion = 2u;
inline constexpr uint32_t WarmMagic = 0x4D574252u; // "RBWM"
inline constexpr uint32_t WarmVersion = 2u;
inline constexpr uint32_t ExactKeyTag = Renderer::Gx2::ExactKeyTag;
inline constexpr const char* CachePrefix = "v4_c1_";

enum class AotCacheMode : uint8_t {
    Both,
    SpirvOnly,
    GlslOnly,
};

using KeyHash = Renderer::Gx2::KeyHash;

struct SarcEntry {
    std::string Name;
    std::span<const uint8_t> Data;
};

inline uint16_t ReadU16Be(const uint8_t* P) {
    return Utils::ReadBe16(P);
}
inline uint16_t ReadU16Le(const uint8_t* P) {
    return Utils::ReadLe16(P);
}
inline uint32_t ReadU32Be(const uint8_t* P) {
    return Utils::ReadBe32(P);
}
inline int32_t ReadI32Be(const uint8_t* P) {
    return static_cast<int32_t>(Utils::ReadBe32(P));
}
inline uint32_t ReadU32Le(const uint8_t* P) {
    return Utils::ReadLe32(P);
}
inline void WriteU32Be(uint8_t* P, uint32_t V) {
    Utils::WriteBe32(P, V);
}

std::string ReadCstr(std::span<const uint8_t> Buf, size_t Offset);
size_t ResolveRel(std::span<const uint8_t> Buf, size_t FieldOffset);
bool ReadFileBytes(const std::filesystem::path& Path, std::vector<uint8_t>& Out);
bool WriteFileAtomic(const std::filesystem::path& Path, const void* Data, size_t Size);
bool DecompressYaz0(std::span<const uint8_t> Src, std::vector<uint8_t>& Dst);
bool ParseSarc(std::span<const uint8_t> Buf, std::vector<SarcEntry>& OutEntries);

uint64_t BytesHash(const void* Data, size_t Bytes);
uint64_t TranslationBodyHash(const std::vector<uint8_t>& Blob);

class ProgressReporter {
public:
    ProgressReporter(const char* Label, const std::atomic<size_t>& Current, size_t Total,
                     std::chrono::milliseconds Interval = std::chrono::seconds(2));
    ~ProgressReporter();

    ProgressReporter(const ProgressReporter&) = delete;
    ProgressReporter& operator=(const ProgressReporter&) = delete;

    void Stop();

private:
    void Run();
    void Report(bool FinalCall);

    const char* Label{nullptr};
    const std::atomic<size_t>& Current;
    size_t Total{0};
    std::chrono::milliseconds Interval;
    std::chrono::steady_clock::time_point Start;
    std::chrono::steady_clock::time_point LastTime;
    size_t LastDone{0};
    size_t LastReported{~size_t(0)};
    double SmoothedRate{0.0};
    std::mutex Mutex;
    std::condition_variable Cv;
    bool Stopped{false};
    std::thread WorkerThread;
};

} // namespace SplatPortEngine::Tools::CachePrepare
