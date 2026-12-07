#include "Types.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace SplatPortEngine::Tools::CachePrepare {

ProgressReporter::ProgressReporter(const char* InLabel, const std::atomic<size_t>& InCurrent, size_t InTotal,
                                   std::chrono::milliseconds InInterval)
    : Label(InLabel), Current(InCurrent), Total(InTotal), Interval(InInterval), Start(std::chrono::steady_clock::now()),
      LastTime(Start) {
    if (Total > 0u) WorkerThread = std::thread([this] { Run(); });
}

ProgressReporter::~ProgressReporter() {
    Stop();
}

void ProgressReporter::Stop() {
    {
        std::lock_guard Lock(Mutex);
        if (Stopped) return;
        Stopped = true;
    }
    Cv.notify_all();
    if (WorkerThread.joinable()) WorkerThread.join();
}

void ProgressReporter::Run() {
    std::unique_lock Lock(Mutex);
    while (!Stopped) {
        if (Cv.wait_for(Lock, Interval, [this] { return Stopped; })) break;
        Lock.unlock();
        Report(false);
        Lock.lock();
    }
    Lock.unlock();
    Report(true);
}

void ProgressReporter::Report(bool FinalCall) {
    const auto Now = std::chrono::steady_clock::now();
    const size_t Done = std::min(Current.load(std::memory_order_relaxed), Total);
    if (FinalCall && Done == LastReported) return;
    LastReported = Done;

    const double Elapsed = std::chrono::duration<double>(Now - Start).count();
    const double Dt = std::chrono::duration<double>(Now - LastTime).count();
    if (Dt > 0.05 && Done > LastDone) {
        const double InstRate = double(Done - LastDone) / Dt;
        SmoothedRate = (SmoothedRate <= 0.0 || InstRate < SmoothedRate * 0.25)
                           ? InstRate
                           : (0.35 * InstRate + 0.65 * SmoothedRate);
        LastDone = Done;
        LastTime = Now;
    }
    const double Pct = Total > 0u ? (100.0 * double(Done) / double(Total)) : 100.0;
    if (!FinalCall && Done < Total && SmoothedRate > 0.0) {
        const double Eta = double(Total - Done) / SmoothedRate;
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "%s: %zu/%zu (%.1f%%) | elapsed %.0fs | ETA %.0fs", Label, Done,
                        Total, Pct, Elapsed, Eta);
    } else {
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "%s: %zu/%zu (%.1f%%) | elapsed %.1fs", Label, Done, Total, Pct,
                        Elapsed);
    }
}

std::string ReadCstr(std::span<const uint8_t> Buf, size_t Offset) {
    if (Offset >= Buf.size()) return {};
    size_t End = Offset;
    while (End < Buf.size() && Buf[End] != 0u) ++End;
    return std::string(reinterpret_cast<const char*>(Buf.data() + Offset), End - Offset);
}

size_t ResolveRel(std::span<const uint8_t> Buf, size_t FieldOffset) {
    if (FieldOffset + 4u > Buf.size()) return 0u;
    const int32_t Delta = ReadI32Be(Buf.data() + FieldOffset);
    if (Delta == 0) return 0u;
    const int64_t Target = int64_t(FieldOffset) + int64_t(Delta);
    if (Target < 0 || size_t(Target) >= Buf.size()) return 0u;
    return size_t(Target);
}

bool ReadFileBytes(const std::filesystem::path& Path, std::vector<uint8_t>& Out) {
    std::error_code Error;
    const auto Sz = std::filesystem::file_size(Path, Error);
    if (Error || Sz > (16ull << 30) || Sz > SIZE_MAX) return false;
    std::FILE* File = std::fopen(Path.string().c_str(), "rb");
    if (!File) return false;
    Out.resize(static_cast<size_t>(Sz));
    size_t Pos = 0u;
    while (Pos < Out.size()) {
        const size_t Chunk = std::min<size_t>(Out.size() - Pos, 64u << 20);
        const size_t N = std::fread(Out.data() + Pos, 1u, Chunk, File);
        if (N == 0u) break;
        Pos += N;
    }
    std::fclose(File);
    return Pos == Out.size();
}

bool WriteFileAtomic(const std::filesystem::path& Path, const void* Data, size_t Size) {
    const std::filesystem::path Temp = Path.string() + ".tmp";
    std::FILE* File = std::fopen(Temp.string().c_str(), "wb");
    if (!File) return false;
    bool Ok = (Size == 0u) || (std::fwrite(Data, 1u, Size, File) == Size);
    Ok = (std::fclose(File) == 0) && Ok;
    std::error_code Error;
    if (Ok) std::filesystem::rename(Temp, Path, Error);
    if (!Ok || Error) {
        std::filesystem::remove(Temp, Error);
        return false;
    }
    return true;
}

bool DecompressYaz0(std::span<const uint8_t> Src, std::vector<uint8_t>& Dst) {
    if (Src.size() < 16u || std::memcmp(Src.data(), "Yaz0", 4u) != 0) return false;
    const uint32_t UncompSize = ReadU32Be(Src.data() + 4u);
    if (UncompSize > (512u << 20)) return false;
    Dst.resize(UncompSize);
    size_t Sp = 16u;
    size_t Dp = 0u;
    uint32_t ValidBits = 0u;
    uint8_t Code = 0u;
    while (Dp < UncompSize && Sp < Src.size()) {
        if (ValidBits == 0u) {
            Code = Src[Sp++];
            ValidBits = 8u;
        }
        if ((Code & 0x80u) != 0u) {
            Dst[Dp++] = Src[Sp++];
        } else {
            if (Sp + 2u > Src.size()) break;
            const uint8_t B1 = Src[Sp++];
            const uint8_t B2 = Src[Sp++];
            const size_t Dist = (size_t(B1 & 0x0Fu) << 8) | B2;
            if (Dist + 1u > Dp) return false;
            size_t CopyPos = Dp - (Dist + 1u);
            size_t N = B1 >> 4;
            if (N == 0u) {
                if (Sp >= Src.size()) break;
                N = size_t(Src[Sp++]) + 0x12u;
            } else {
                N += 2u;
            }
            for (size_t I = 0u; I < N && Dp < UncompSize; ++I) Dst[Dp++] = Dst[CopyPos++];
        }
        Code <<= 1;
        --ValidBits;
    }
    return Dp == UncompSize;
}

bool ParseSarc(std::span<const uint8_t> Buf, std::vector<SarcEntry>& OutEntries) {
    OutEntries.clear();
    if (Buf.size() < 20u || std::memcmp(Buf.data(), "SARC", 4u) != 0) return false;
    const bool Be = (Buf[6] == 0xFEu && Buf[7] == 0xFFu);
    auto U16 = [&](size_t Off) { return Be ? ReadU16Be(Buf.data() + Off) : ReadU16Le(Buf.data() + Off); };
    auto U32 = [&](size_t Off) { return Be ? ReadU32Be(Buf.data() + Off) : ReadU32Le(Buf.data() + Off); };

    const uint32_t DataOff = U32(12u);
    const size_t SfatOff = 0x14u;
    if (SfatOff + 12u > Buf.size() || std::memcmp(Buf.data() + SfatOff, "SFAT", 4u) != 0) return false;
    const uint16_t NodeCount = U16(SfatOff + 6u);
    const size_t NodesOff = SfatOff + 12u;
    const size_t SfntOff = NodesOff + size_t(NodeCount) * 16u;
    if (SfntOff + 8u > Buf.size() || std::memcmp(Buf.data() + SfntOff, "SFNT", 4u) != 0) return false;

    OutEntries.reserve(NodeCount);
    for (uint16_t I = 0u; I < NodeCount; ++I) {
        const size_t N = NodesOff + size_t(I) * 16u;
        const uint32_t Flags = U32(N + 4u);
        const uint32_t Start = U32(N + 8u);
        const uint32_t End = U32(N + 12u);
        if (End < Start || size_t(DataOff) + End > Buf.size()) continue;
        std::string Name = ((Flags & 0x01000000u) != 0u) ? ReadCstr(Buf, SfntOff + 8u + size_t(Flags & 0xFFFFu) * 4u)
                                                         : ("node_" + std::to_string(I));
        OutEntries.push_back({std::move(Name), Buf.subspan(size_t(DataOff) + Start, End - Start)});
    }
    return true;
}

uint64_t BytesHash(const void* Data, size_t Bytes) {
    KeyHash H;
    H.Add(Data, Bytes);
    return H.Finish();
}

uint64_t TranslationBodyHash(const std::vector<uint8_t>& Blob) {
    KeyHash H;
    H.Add(Blob.data(), std::min<size_t>(Blob.size(), 8u));
    if (Blob.size() > 16u) H.Add(Blob.data() + 16u, Blob.size() - 16u);
    return H.Finish();
}

} // namespace SplatPortEngine::Tools::CachePrepare
