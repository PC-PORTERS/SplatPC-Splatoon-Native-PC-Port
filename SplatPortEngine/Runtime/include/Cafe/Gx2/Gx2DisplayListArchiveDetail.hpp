#pragma once

#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"

#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail::ArchiveDetail {

enum class ArchiveKind : uint8_t { Static = 0, Dynamic = 1, Transient = 2, PinnedOrigin = 3 };

struct FileDeleter {
    void operator()(std::FILE* File) const {
        if (File) std::fclose(File);
    }
};

struct ArchiveSlot {
    std::unique_ptr<std::FILE, FileDeleter> File;
    std::vector<char> IoBuffer;
    uint64_t Gen{0};
    uint64_t EndOffset{0};
    bool AtEnd{true};
};

inline constexpr uint64_t OffsetMask = (1ull << 40) - 1ull;
inline constexpr uint64_t GenMask = 0xFFFFFull;
inline constexpr uint64_t TierShift = 60u;
inline constexpr uint64_t TierMask = 3ull;
inline constexpr uint64_t BakedBit = 1ull << 62;
inline constexpr size_t IoBufferBytes = 64u << 10;
inline constexpr size_t RollingMaxEntryBytes = 64u << 10;

struct ArchiveTier {
    std::mutex Mutex;
    ArchiveSlot Current;
    ArchiveSlot Previous;
    size_t MaxGenBytes{0};
    std::atomic<uint64_t> MinLiveGen{0};
    std::atomic<uint64_t> LatestGen{0};
    explicit ArchiveTier(size_t Limit) : MaxGenBytes(Limit) {}
};

ArchiveTier& TierByKind(ArchiveKind Kind);
bool Seek(std::FILE* File, uint64_t Offset);
int64_t Tell(std::FILE* File);
bool EnsureOpenLocked(ArchiveSlot& Slot);
void RotateGenerationLocked(ArchiveTier& T, ArchiveKind Kind);
ArchiveSlot* FindSlotLocked(ArchiveTier& T, uint64_t Gen);
uint64_t EstimateCommandBytes(const RecordedCommand& C);
bool WritePackedCommand(std::FILE* File, const RecordedCommand& C);
bool ReadPackedCommand(std::FILE* File, RecordedCommand& C);

template <typename T> bool WritePod(std::FILE* File, const T& Value) {
    return std::fwrite(&Value, sizeof(T), 1u, File) == 1u;
}
template <typename T> bool ReadPod(std::FILE* File, T& Out) {
    return std::fread(&Out, sizeof(T), 1u, File) == 1u;
}
template <typename T> bool WriteSpan(std::FILE* File, const std::vector<T>& Vec) {
    return Vec.empty() || std::fwrite(Vec.data(), sizeof(T), Vec.size(), File) == Vec.size();
}
template <typename T> bool ReadVec(std::FILE* File, uint32_t Count, std::vector<T>& Vec) {
    if (!Count) return true;
    Vec.resize(Count);
    return std::fread(Vec.data(), sizeof(T), Count, File) == Count;
}

template <class WriteBodyFn>
uint64_t WritePayload(bool IsBaked, ArchiveKind Kind, uint64_t EstBytes, WriteBodyFn&& WriteBody) {
    if ((Kind == ArchiveKind::Dynamic || Kind == ArchiveKind::Transient) && EstBytes > RollingMaxEntryBytes) {
        return NotArchivedOffset();
    }
    auto& T = TierByKind(Kind);
    std::lock_guard Guard(T.Mutex);
    if (EstBytes > T.MaxGenBytes) return NotArchivedOffset();
    if (T.Current.File && T.Current.EndOffset > 0u && T.Current.EndOffset + EstBytes > T.MaxGenBytes) {
        RotateGenerationLocked(T, Kind);
    }
    if (!EnsureOpenLocked(T.Current)) return NotArchivedOffset();
    auto& Slot = T.Current;
    if (!Slot.AtEnd && !Seek(Slot.File.get(), Slot.EndOffset)) return NotArchivedOffset();
    const uint64_t Start = Slot.EndOffset;
    if (Start > OffsetMask || !WriteBody(Slot.File.get())) {
        std::clearerr(Slot.File.get());
        Slot.AtEnd = false;
        return NotArchivedOffset();
    }
    const int64_t EndPos = Tell(Slot.File.get());
    if (EndPos < 0 || uint64_t(EndPos) < Start) return NotArchivedOffset();
    Slot.EndOffset = static_cast<uint64_t>(EndPos);
    Slot.AtEnd = true;
    return (uint64_t(Kind) << TierShift) | (IsBaked ? BakedBit : 0ull) | ((Slot.Gen & GenMask) << 40) |
           (Start & OffsetMask);
}

template <class ReadBodyFn>
auto ReadPayload(uint64_t Token, bool ExpectBaked, ReadBodyFn&& ReadBody) -> decltype(ReadBody(nullptr)) {
    using ResultT = decltype(ReadBody(nullptr));
    const uint64_t TierVal = (Token >> TierShift) & TierMask;
    if (Token == NotArchivedOffset() || ((Token & BakedBit) != 0u) != ExpectBaked || TierVal > 3u) return ResultT{};
    auto& T = TierByKind(static_cast<ArchiveKind>(TierVal));
    const uint64_t Gen = (Token >> 40) & GenMask;
    const uint64_t Offset = Token & OffsetMask;
    std::lock_guard Guard(T.Mutex);
    ArchiveSlot* Slot = FindSlotLocked(T, Gen);
    if (!Slot || !Slot->File || std::fflush(Slot->File.get()) != 0 || !Seek(Slot->File.get(), Offset)) {
        return ResultT{};
    }
    Slot->AtEnd = false;
    return ReadBody(Slot->File.get());
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail::ArchiveDetail
