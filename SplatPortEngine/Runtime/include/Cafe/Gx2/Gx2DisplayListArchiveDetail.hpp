#pragma once

#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail::ArchiveDetail {

enum class ArchiveKind : uint8_t { Static = 0, Dynamic = 1, Transient = 2, PinnedOrigin = 3, Staging = 4 };

struct FileDeleter {
    void operator()(std::FILE* File) const {
        if (File) std::fclose(File);
    }
};

struct ArchiveSlot {
    std::vector<char> IoBuffer;
    std::unique_ptr<std::FILE, FileDeleter> File;
    uint64_t Gen{0};
    uint64_t EndOffset{0};
    bool AtEnd{true};
};

inline constexpr uint64_t OffsetMask = (1ull << 40) - 1ull;
inline constexpr uint64_t GenMask = 0x7FFFFull;
inline constexpr uint64_t TierShift = 59u;
inline constexpr uint64_t TierMask = 7ull;
inline constexpr uint64_t BakedBit = 1ull << 62;
inline constexpr size_t IoBufferBytes = 64u << 10;
inline constexpr size_t RollingMaxEntryBytes = 64u << 10;
inline constexpr size_t ArchiveSlotCount = 4u;
inline constexpr size_t DedupSetCount = 16384u;
inline constexpr size_t DedupWays = 8u;

struct DedupSlot {
    uint64_t Hash{0};
    uint64_t Token{UINT64_MAX};
};

struct DedupSet {
    DedupSlot Ways[DedupWays]{};
};

struct ArchiveTier {
    std::mutex Mutex;
    std::array<ArchiveSlot, ArchiveSlotCount> Slots{};
    size_t CurrentIdx{0};
    std::vector<DedupSet> Dedup;
    size_t MaxGenBytes{0};
    std::atomic<uint64_t> MinLiveGen{0};
    std::atomic<uint64_t> LatestGen{0};
    explicit ArchiveTier(size_t Limit) : MaxGenBytes(Limit) {}
    ArchiveSlot& Current() { return Slots[CurrentIdx]; }
};

ArchiveTier& TierByKind(ArchiveKind Kind);
bool Seek(std::FILE* File, uint64_t Offset);
int64_t Tell(std::FILE* File);
bool EnsureOpenLocked(ArchiveSlot& Slot);
void RotateGenerationLocked(ArchiveTier& T, ArchiveKind Kind);
ArchiveSlot* FindSlotLocked(ArchiveTier& T, uint64_t Gen);
uint64_t EstimateCommandBytes(const RecordedCommand& C);
void AppendPod(std::vector<uint8_t>& Buf, const void* Data, size_t Bytes);
template <typename T> void AppendValue(std::vector<uint8_t>& Buf, const T& Value) {
    AppendPod(Buf, &Value, sizeof(T));
}
bool ReadFromBuf(const uint8_t*& Ptr, const uint8_t* End, void* Out, size_t Bytes);
template <typename T> bool ReadValue(const uint8_t*& Ptr, const uint8_t* End, T& Out) {
    return ReadFromBuf(Ptr, End, &Out, sizeof(T));
}
void AppendPackedCommand(std::vector<uint8_t>& Buf, const RecordedCommand& C);
bool ReadPackedCommand(const uint8_t*& Ptr, const uint8_t* End, RecordedCommand& C);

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
    if (!Count) {
        Vec.clear();
        return true;
    }
    Vec.resize(Count);
    return std::fread(Vec.data(), sizeof(T), Count, File) == Count;
}

template <class VerifyMatchFn, class WriteBodyFn>
uint64_t WritePayloadDedup(bool IsBaked, ArchiveKind Kind, uint64_t EstBytes, bool EnableDedup, uint64_t ContentHash,
                           VerifyMatchFn&& VerifyMatch, WriteBodyFn&& WriteBody) {
    if ((Kind == ArchiveKind::Dynamic || Kind == ArchiveKind::Transient) && EstBytes > RollingMaxEntryBytes) {
        return NotArchivedOffset();
    }
    auto& T = TierByKind(Kind);
    std::lock_guard Guard(T.Mutex);
    if (EstBytes > T.MaxGenBytes) return NotArchivedOffset();

    auto& Cur = T.Current();
    const bool UseDedup = EnableDedup && (Kind == ArchiveKind::Static || Kind == ArchiveKind::PinnedOrigin ||
                                          Kind == ArchiveKind::Staging);
    if (UseDedup && !T.Dedup.empty() && Cur.File) {
        auto& Set = T.Dedup[ContentHash & (T.Dedup.size() - 1u)];
        for (size_t W = 0u; W < DedupWays; ++W) {
            const DedupSlot Entry = Set.Ways[W];
            if (Entry.Token == NotArchivedOffset() || Entry.Hash != ContentHash) continue;
            if (((Entry.Token & BakedBit) != 0u) != IsBaked || ((Entry.Token >> 40) & GenMask) != Cur.Gen) continue;
            if (std::fflush(Cur.File.get()) == 0 && Seek(Cur.File.get(), Entry.Token & OffsetMask)) {
                Cur.AtEnd = false;
                if (VerifyMatch(Cur.File.get())) {
                    for (size_t K = W; K > 0u; --K) Set.Ways[K] = Set.Ways[K - 1u];
                    Set.Ways[0] = Entry;
                    return Entry.Token;
                }
                std::clearerr(Cur.File.get());
            }
        }
    }

    if (T.Current().File && T.Current().EndOffset > 0u && T.Current().EndOffset + EstBytes > T.MaxGenBytes) {
        RotateGenerationLocked(T, Kind);
    }
    auto& Slot = T.Current();
    if (!EnsureOpenLocked(Slot)) return NotArchivedOffset();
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
    const uint64_t Token = (uint64_t(Kind) << TierShift) | (IsBaked ? BakedBit : 0ull) | ((Slot.Gen & GenMask) << 40) |
                           (Start & OffsetMask);
    if (UseDedup) {
        if (T.Dedup.empty()) T.Dedup.resize(DedupSetCount);
        auto& Set = T.Dedup[ContentHash & (T.Dedup.size() - 1u)];
        size_t Dest = DedupWays - 1u;
        for (size_t W = 0u; W < DedupWays; ++W) {
            if (Set.Ways[W].Token == NotArchivedOffset() || ((Set.Ways[W].Token >> 40) & GenMask) != Slot.Gen) {
                Dest = W;
                break;
            }
        }
        for (size_t W = Dest; W > 0u; --W) Set.Ways[W] = Set.Ways[W - 1u];
        Set.Ways[0] = {ContentHash, Token};
    }
    return Token;
}

template <class WriteBodyFn>
uint64_t WritePayload(bool IsBaked, ArchiveKind Kind, uint64_t EstBytes, WriteBodyFn&& WriteBody) {
    return WritePayloadDedup(
        IsBaked, Kind, EstBytes, false, 0ull, [](std::FILE*) { return false; }, std::forward<WriteBodyFn>(WriteBody));
}

template <class ReadBodyFn>
auto ReadPayload(uint64_t Token, bool ExpectBaked, ReadBodyFn&& ReadBody, const char** OutReason = nullptr)
    -> decltype(ReadBody(nullptr, nullptr)) {
    using ResultT = decltype(ReadBody(nullptr, nullptr));
    const uint64_t TierVal = (Token >> TierShift) & TierMask;
    if (Token == NotArchivedOffset() || ((Token & BakedBit) != 0u) != ExpectBaked || TierVal > 4u) {
        if (OutReason) *OutReason = "bad_token";
        return ResultT{};
    }
    auto& T = TierByKind(static_cast<ArchiveKind>(TierVal));
    const uint64_t Gen = (Token >> 40) & GenMask;
    const uint64_t Offset = Token & OffsetMask;
    std::lock_guard Guard(T.Mutex);
    ArchiveSlot* Slot = FindSlotLocked(T, Gen);
    if (!Slot || !Slot->File) {
        if (OutReason) *OutReason = "expired_gen";
        return ResultT{};
    }
    if (std::fflush(Slot->File.get()) != 0) {
        if (OutReason) *OutReason = "fflush_fail";
        return ResultT{};
    }
    if (!Seek(Slot->File.get(), Offset)) {
        if (OutReason) *OutReason = "seek_fail";
        return ResultT{};
    }
    Slot->AtEnd = false;
    ResultT Out = ReadBody(Slot->File.get(), OutReason);
    std::clearerr(Slot->File.get());
    return Out;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail::ArchiveDetail
