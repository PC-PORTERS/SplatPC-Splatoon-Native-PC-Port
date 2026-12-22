#include "Cafe/Gx2/Gx2DisplayListArchiveDetail.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace ArchiveDetail {

ArchiveTier& TierByKind(ArchiveKind Kind) {
    // 4 sub-generations keep the same total cap while raising worst-case retention from 50% to 75%.
    static ArchiveTier Static(32ull << 20);
    static ArchiveTier Dynamic(8ull << 20);
    static ArchiveTier Transient(12ull << 20);
    static ArchiveTier PinnedOrigin(64ull << 20);
    static ArchiveTier Staging(64ull << 20);
    if (Kind == ArchiveKind::Dynamic) return Dynamic;
    if (Kind == ArchiveKind::Transient) return Transient;
    if (Kind == ArchiveKind::PinnedOrigin) return PinnedOrigin;
    if (Kind == ArchiveKind::Staging) return Staging;
    return Static;
}

static const char* TierName(ArchiveKind Kind) {
    switch (Kind) {
    case ArchiveKind::Static: return "Static";
    case ArchiveKind::Dynamic: return "Dynamic";
    case ArchiveKind::Transient: return "Transient";
    case ArchiveKind::PinnedOrigin: return "PinnedOrigin";
    case ArchiveKind::Staging: return "Staging";
    }
    return "Unknown";
}

bool Seek(std::FILE* File, uint64_t Offset) {
#if defined(_WIN32)
    return ::_fseeki64(File, static_cast<long long>(Offset), SEEK_SET) == 0;
#else
    return ::fseeko(File, static_cast<off_t>(Offset), SEEK_SET) == 0;
#endif
}

int64_t Tell(std::FILE* File) {
#if defined(_WIN32)
    return static_cast<int64_t>(::_ftelli64(File));
#else
    return static_cast<int64_t>(::ftello(File));
#endif
}

bool EnsureOpenLocked(ArchiveSlot& Slot) {
    if (Slot.File) return true;
    Slot.File.reset(std::tmpfile());
    if (!Slot.File) return false;
    Slot.IoBuffer.resize(IoBufferBytes);
    std::setvbuf(Slot.File.get(), Slot.IoBuffer.data(), _IOFBF, Slot.IoBuffer.size());
    Slot.EndOffset = 0;
    Slot.AtEnd = true;
    return true;
}

uint64_t EstimateCommandBytes(const RecordedCommand& C) {
    return 2u + (C.Fn ? sizeof(C.Fn) : 0u) + (C.DescFn ? sizeof(C.DescFn) : 0u) + C.R.size() * sizeof(uint32_t) +
           C.F.size() * sizeof(double) + 8u + C.Words.size() * sizeof(uint32_t) + C.Descriptor.size();
}

void AppendPod(std::vector<uint8_t>& Buf, const void* Data, size_t Bytes) {
    if (!Bytes) return;
    const auto* Ptr = static_cast<const uint8_t*>(Data);
    Buf.insert(Buf.end(), Ptr, Ptr + Bytes);
}

bool ReadFromBuf(const uint8_t*& Ptr, const uint8_t* End, void* Out, size_t Bytes) {
    if (size_t(End - Ptr) < Bytes) return false;
    if (Bytes) std::memcpy(Out, Ptr, Bytes);
    Ptr += Bytes;
    return true;
}

void AppendPackedCommand(std::vector<uint8_t>& Buf, const RecordedCommand& C) {
    static constexpr std::array<double, 8> ZeroF{};
    const bool HasF = std::memcmp(C.F.data(), ZeroF.data(), sizeof(C.F)) != 0;
    const uint8_t Flags = (C.Fn ? 1u : 0u) | (C.DescFn ? 2u : 0u) | (HasF ? 4u : 0u) | (C.Words.empty() ? 0u : 8u) |
                          (C.Descriptor.empty() ? 0u : 16u);
    uint8_t RMask = 0u;
    for (unsigned I = 0u; I < 8u; ++I) {
        if (C.R[I] != 0u) RMask |= static_cast<uint8_t>(1u << I);
    }
    AppendValue(Buf, Flags);
    AppendValue(Buf, RMask);
    if (Flags & 1u) AppendValue(Buf, C.Fn);
    if (Flags & 2u) AppendValue(Buf, C.DescFn);
    for (unsigned I = 0u; I < 8u; ++I) {
        if (RMask & (1u << I)) AppendValue(Buf, C.R[I]);
    }
    if (HasF) AppendValue(Buf, C.F);
    if (Flags & 8u) {
        const uint32_t WC = static_cast<uint32_t>(C.Words.size());
        AppendValue(Buf, WC);
        AppendPod(Buf, C.Words.data(), C.Words.size() * sizeof(uint32_t));
    }
    if (Flags & 16u) {
        const uint32_t DC = static_cast<uint32_t>(C.Descriptor.size());
        AppendValue(Buf, DC);
        AppendPod(Buf, C.Descriptor.data(), C.Descriptor.size());
    }
}

bool ReadPackedCommand(const uint8_t*& Ptr, const uint8_t* End, RecordedCommand& C) {
    uint8_t Flags = 0u, RMask = 0u;
    if (!ReadValue(Ptr, End, Flags) || !ReadValue(Ptr, End, RMask)) return false;
    if ((Flags & 1u) && !ReadValue(Ptr, End, C.Fn)) return false;
    if ((Flags & 2u) && !ReadValue(Ptr, End, C.DescFn)) return false;
    for (unsigned I = 0u; I < 8u; ++I) {
        if ((RMask & (1u << I)) && !ReadValue(Ptr, End, C.R[I])) return false;
    }
    if ((Flags & 4u) && !ReadValue(Ptr, End, C.F)) return false;
    if (Flags & 8u) {
        uint32_t WC = 0u;
        if (!ReadValue(Ptr, End, WC) || size_t(End - Ptr) < size_t(WC) * sizeof(uint32_t)) return false;
        C.Words.resize(WC);
        if (WC && !ReadFromBuf(Ptr, End, C.Words.data(), size_t(WC) * sizeof(uint32_t))) return false;
    }
    if (Flags & 16u) {
        uint32_t DC = 0u;
        if (!ReadValue(Ptr, End, DC) || size_t(End - Ptr) < DC) return false;
        C.Descriptor.resize(DC);
        if (DC && !ReadFromBuf(Ptr, End, C.Descriptor.data(), DC)) return false;
    }
    return true;
}

void RotateGenerationLocked(ArchiveTier& T, ArchiveKind Kind) {
    auto& Cur = T.Current();
    if (Cur.Gen >= GenMask) {
        T.Slots = {};
        T.CurrentIdx = 0u;
        T.MinLiveGen.store(0u, std::memory_order_release);
        T.LatestGen.store(0u, std::memory_order_release);
        return;
    }
    const uint64_t NextGen = Cur.Gen + 1u;
    if (Cur.File) std::fflush(Cur.File.get());
    T.CurrentIdx = (T.CurrentIdx + 1u) % ArchiveSlotCount;
    const bool DroppedOld = T.Slots[T.CurrentIdx].File != nullptr;
    const uint64_t DroppedGen = T.Slots[T.CurrentIdx].Gen;
    T.Slots[T.CurrentIdx] = {};
    T.Slots[T.CurrentIdx].Gen = NextGen;
    uint64_t MinGen = NextGen;
    for (const auto& Slot : T.Slots) {
        if (Slot.File && Slot.Gen < MinGen) MinGen = Slot.Gen;
    }
    T.LatestGen.store(NextGen, std::memory_order_release);
    T.MinLiveGen.store(MinGen, std::memory_order_release);
    if (DroppedOld &&
        (Kind == ArchiveKind::Static || Kind == ArchiveKind::Staging || Kind == ArchiveKind::PinnedOrigin)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg",
                        "%s DL archive rotated to gen=%llu (dropped gen=%llu min_gen=%llu)", TierName(Kind),
                        static_cast<unsigned long long>(NextGen), static_cast<unsigned long long>(DroppedGen),
                        static_cast<unsigned long long>(MinGen));
    }
}

ArchiveSlot* FindSlotLocked(ArchiveTier& T, uint64_t Gen) {
    for (auto& Slot : T.Slots) {
        if (Slot.File && Slot.Gen == Gen) return &Slot;
    }
    return nullptr;
}

} // namespace ArchiveDetail

uint64_t NotArchivedOffset() {
    return UINT64_MAX;
}

bool IsArchiveTokenLive(uint64_t Token) {
    const uint64_t TierVal = (Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask;
    if (Token == NotArchivedOffset() || TierVal > 4u) return false;
    const auto& T = ArchiveDetail::TierByKind(static_cast<ArchiveDetail::ArchiveKind>(TierVal));
    const uint64_t Gen = (Token >> 40) & ArchiveDetail::GenMask;
    return Gen >= T.MinLiveGen.load(std::memory_order_acquire) && Gen <= T.LatestGen.load(std::memory_order_acquire);
}

bool IsArchiveTokenPinned(uint64_t Token) {
    return Token != NotArchivedOffset() && ((Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask) ==
                                               uint64_t(ArchiveDetail::ArchiveKind::PinnedOrigin);
}

bool IsArchiveTokenCurrentGen(uint64_t Token) {
    const uint64_t TierVal = (Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask;
    if (Token == NotArchivedOffset() || TierVal > 4u) return false;
    const auto& T = ArchiveDetail::TierByKind(static_cast<ArchiveDetail::ArchiveKind>(TierVal));
    const uint64_t Gen = (Token >> 40) & ArchiveDetail::GenMask;
    return Gen == T.LatestGen.load(std::memory_order_acquire);
}

ArchiveTokenStatus InspectArchiveToken(uint64_t Token) {
    ArchiveTokenStatus Out{};
    if (Token == NotArchivedOffset()) return Out;
    Out.Tier = static_cast<uint32_t>((Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask);
    Out.Gen = (Token >> 40) & ArchiveDetail::GenMask;
    Out.Offset = Token & ArchiveDetail::OffsetMask;
    if (Out.Tier <= 4u) {
        const auto& T = ArchiveDetail::TierByKind(static_cast<ArchiveDetail::ArchiveKind>(Out.Tier));
        Out.MinLiveGen = T.MinLiveGen.load(std::memory_order_acquire);
        Out.LatestGen = T.LatestGen.load(std::memory_order_acquire);
    }
    return Out;
}

void SetArchiveGenerationLimitForTest(size_t MaxGenBytes) {
    // Keep total bounded tier capacity at 2 * MaxGenBytes across all 4 rolling sub-generation slots.
    const size_t PerSlot =
        MaxGenBytes ? std::max<size_t>(1u, MaxGenBytes / (ArchiveDetail::ArchiveSlotCount / 2u)) : 0u;
    auto ResetTier = [](ArchiveDetail::ArchiveKind Kind, size_t Limit) {
        auto& T = ArchiveDetail::TierByKind(Kind);
        std::lock_guard Guard(T.Mutex);
        T.Slots = {};
        T.CurrentIdx = 0u;
        T.Dedup.clear();
        T.MaxGenBytes = Limit;
        T.MinLiveGen.store(0u, std::memory_order_release);
        T.LatestGen.store(0u, std::memory_order_release);
    };
    ResetTier(ArchiveDetail::ArchiveKind::Static, PerSlot ? PerSlot : (32ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::Dynamic, PerSlot ? PerSlot : (8ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::Transient, PerSlot ? PerSlot : (12ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::PinnedOrigin, PerSlot ? PerSlot : (64ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::Staging, PerSlot ? PerSlot : (64ull << 20));
}

uint64_t ArchiveCommands(const std::vector<RecordedCommand>& Commands, bool ExecutedAtOrigin, bool StillAtOrigin,
                         bool StagingOrigin) {
    static thread_local std::vector<uint8_t> RawBuf;
    static thread_local std::vector<uint8_t> CheckBuf;
    RawBuf.clear();
    ArchiveDetail::AppendValue(RawBuf, static_cast<uint32_t>(Commands.size()));
    for (const auto& Cmd : Commands) ArchiveDetail::AppendPackedCommand(RawBuf, Cmd);
    const uint64_t EstBytes = sizeof(uint32_t) + RawBuf.size();
    const auto Kind = StillAtOrigin ? ArchiveDetail::ArchiveKind::PinnedOrigin
                                    : (ExecutedAtOrigin ? ArchiveDetail::ArchiveKind::Dynamic
                                                        : (StagingOrigin ? ArchiveDetail::ArchiveKind::Staging
                                                                         : ArchiveDetail::ArchiveKind::Static));
    const bool EnableDedup = Kind == ArchiveDetail::ArchiveKind::Static ||
                             Kind == ArchiveDetail::ArchiveKind::PinnedOrigin ||
                             Kind == ArchiveDetail::ArchiveKind::Staging;
    const uint64_t ContentHash = EnableDedup ? Utils::HashBytes(RawBuf.data(), RawBuf.size()) : 0ull;
    const uint64_t Token = ArchiveDetail::WritePayloadDedup(
        false, Kind, EstBytes, EnableDedup, ContentHash,
        [&](std::FILE* File) {
            uint32_t StoredLen = 0u;
            if (!ArchiveDetail::ReadPod(File, StoredLen) || StoredLen != RawBuf.size()) return false;
            return ArchiveDetail::ReadVec(File, StoredLen, CheckBuf) &&
                   std::memcmp(CheckBuf.data(), RawBuf.data(), RawBuf.size()) == 0;
        },
        [&](std::FILE* File) {
            const uint32_t Len = static_cast<uint32_t>(RawBuf.size());
            return ArchiveDetail::WritePod(File, Len) && ArchiveDetail::WriteSpan(File, RawBuf);
        });
    if (RawBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(RawBuf);
    if (CheckBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(CheckBuf);
    return Token;
}

SharedCommands RestoreArchivedCommands(uint64_t Token, const char** OutReason) {
    return ArchiveDetail::ReadPayload(
        Token, false,
        [](std::FILE* File, const char** Reason) -> SharedCommands {
            uint32_t Len = 0u;
            std::vector<uint8_t> Raw;
            if (!ArchiveDetail::ReadPod(File, Len)) {
                if (Reason) *Reason = "read_hdr_fail";
                return nullptr;
            }
            if (!ArchiveDetail::ReadVec(File, Len, Raw)) {
                if (Reason) *Reason = "read_body_fail";
                return nullptr;
            }
            const uint8_t* Ptr = Raw.data();
            const uint8_t* const End = Ptr + Raw.size();
            uint32_t Count = 0u;
            if (!ArchiveDetail::ReadValue(Ptr, End, Count)) {
                if (Reason) *Reason = "deserialize_fail";
                return nullptr;
            }
            auto Out = std::make_shared<std::vector<RecordedCommand>>(Count);
            for (uint32_t I = 0u; I < Count; ++I) {
                if (!ArchiveDetail::ReadPackedCommand(Ptr, End, (*Out)[I])) {
                    if (Reason) *Reason = "deserialize_fail";
                    return nullptr;
                }
            }
            return Out;
        },
        OutReason);
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
