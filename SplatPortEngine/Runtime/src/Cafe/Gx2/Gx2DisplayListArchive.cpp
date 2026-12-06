#include "Cafe/Gx2/Gx2DisplayListArchiveDetail.hpp"
#include "Utils.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace ArchiveDetail {

ArchiveTier& TierByKind(ArchiveKind Kind) {
    static ArchiveTier Static(128ull << 20);
    static ArchiveTier Dynamic(16ull << 20);
    static ArchiveTier Transient(24ull << 20);
    static ArchiveTier PinnedOrigin(128ull << 20);
    if (Kind == ArchiveKind::Dynamic) return Dynamic;
    if (Kind == ArchiveKind::Transient) return Transient;
    if (Kind == ArchiveKind::PinnedOrigin) return PinnedOrigin;
    return Static;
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

bool WritePackedCommand(std::FILE* File, const RecordedCommand& C) {
    static constexpr std::array<double, 8> ZeroF{};
    const bool HasF = std::memcmp(C.F.data(), ZeroF.data(), sizeof(C.F)) != 0;
    const uint8_t Flags = (C.Fn ? 1u : 0u) | (C.DescFn ? 2u : 0u) | (HasF ? 4u : 0u) | (C.Words.empty() ? 0u : 8u) |
                          (C.Descriptor.empty() ? 0u : 16u);
    uint8_t RMask = 0u;
    for (unsigned I = 0u; I < 8u; ++I) {
        if (C.R[I] != 0u) RMask |= static_cast<uint8_t>(1u << I);
    }
    if (!WritePod(File, Flags) || !WritePod(File, RMask)) return false;
    if ((Flags & 1u) && !WritePod(File, C.Fn)) return false;
    if ((Flags & 2u) && !WritePod(File, C.DescFn)) return false;
    for (unsigned I = 0u; I < 8u; ++I) {
        if ((RMask & (1u << I)) && !WritePod(File, C.R[I])) return false;
    }
    if (HasF && !WritePod(File, C.F)) return false;
    if (Flags & 8u) {
        const uint32_t WC = static_cast<uint32_t>(C.Words.size());
        if (!WritePod(File, WC) || !WriteSpan(File, C.Words)) return false;
    }
    if (Flags & 16u) {
        const uint32_t DC = static_cast<uint32_t>(C.Descriptor.size());
        if (!WritePod(File, DC) || !WriteSpan(File, C.Descriptor)) return false;
    }
    return true;
}

bool ReadPackedCommand(std::FILE* File, RecordedCommand& C) {
    uint8_t Flags = 0u, RMask = 0u;
    if (!ReadPod(File, Flags) || !ReadPod(File, RMask)) return false;
    if ((Flags & 1u) && !ReadPod(File, C.Fn)) return false;
    if ((Flags & 2u) && !ReadPod(File, C.DescFn)) return false;
    for (unsigned I = 0u; I < 8u; ++I) {
        if ((RMask & (1u << I)) && !ReadPod(File, C.R[I])) return false;
    }
    if ((Flags & 4u) && !ReadPod(File, C.F)) return false;
    if (Flags & 8u) {
        uint32_t WC = 0u;
        if (!ReadPod(File, WC) || !ReadVec(File, WC, C.Words)) return false;
    }
    if (Flags & 16u) {
        uint32_t DC = 0u;
        if (!ReadPod(File, DC) || !ReadVec(File, DC, C.Descriptor)) return false;
    }
    return true;
}

void RotateGenerationLocked(ArchiveTier& T, ArchiveKind Kind) {
    if (T.Current.Gen >= GenMask) {
        T.Previous = {};
        T.Current = {};
        T.MinLiveGen.store(0u, std::memory_order_release);
        T.LatestGen.store(0u, std::memory_order_release);
        return;
    }
    const uint64_t NextGen = T.Current.Gen + 1u;
    if (T.Current.File) std::fflush(T.Current.File.get());
    T.Previous = std::move(T.Current);
    T.Current = {};
    T.Current.Gen = NextGen;
    T.LatestGen.store(T.Current.Gen, std::memory_order_release);
    T.MinLiveGen.store(T.Previous.File ? T.Previous.Gen : T.Current.Gen, std::memory_order_release);
    if (Kind == ArchiveKind::Static) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "Static DL archive rotated to gen=%llu",
                        static_cast<unsigned long long>(NextGen));
    }
}

ArchiveSlot* FindSlotLocked(ArchiveTier& T, uint64_t Gen) {
    if (T.Current.File && T.Current.Gen == Gen) return &T.Current;
    if (T.Previous.File && T.Previous.Gen == Gen) return &T.Previous;
    return nullptr;
}

} // namespace ArchiveDetail

uint64_t NotArchivedOffset() {
    return UINT64_MAX;
}

bool IsArchiveTokenLive(uint64_t Token) {
    const uint64_t TierVal = (Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask;
    if (Token == NotArchivedOffset() || TierVal > 3u) return false;
    const auto& T = ArchiveDetail::TierByKind(static_cast<ArchiveDetail::ArchiveKind>(TierVal));
    const uint64_t Gen = (Token >> 40) & ArchiveDetail::GenMask;
    return Gen >= T.MinLiveGen.load(std::memory_order_acquire) && Gen <= T.LatestGen.load(std::memory_order_acquire);
}

bool IsArchiveTokenPinned(uint64_t Token) {
    return Token != NotArchivedOffset() && ((Token >> ArchiveDetail::TierShift) & ArchiveDetail::TierMask) ==
                                               uint64_t(ArchiveDetail::ArchiveKind::PinnedOrigin);
}

void SetArchiveGenerationLimitForTest(size_t MaxGenBytes) {
    auto ResetTier = [](ArchiveDetail::ArchiveKind Kind, size_t Limit) {
        auto& T = ArchiveDetail::TierByKind(Kind);
        std::lock_guard Guard(T.Mutex);
        T.Current = {};
        T.Previous = {};
        T.MaxGenBytes = Limit;
        T.MinLiveGen.store(0u, std::memory_order_release);
        T.LatestGen.store(0u, std::memory_order_release);
    };
    ResetTier(ArchiveDetail::ArchiveKind::Static, MaxGenBytes ? MaxGenBytes : (128ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::Dynamic, MaxGenBytes ? MaxGenBytes : (16ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::Transient, MaxGenBytes ? MaxGenBytes : (24ull << 20));
    ResetTier(ArchiveDetail::ArchiveKind::PinnedOrigin, MaxGenBytes ? MaxGenBytes : (128ull << 20));
}

uint64_t ArchiveCommands(const std::vector<RecordedCommand>& Commands, bool ExecutedAtOrigin, bool StillAtOrigin) {
    uint64_t EstBytes = sizeof(uint32_t);
    for (const auto& Cmd : Commands) EstBytes += ArchiveDetail::EstimateCommandBytes(Cmd);
    const auto Kind =
        StillAtOrigin ? ArchiveDetail::ArchiveKind::PinnedOrigin
                      : (ExecutedAtOrigin ? ArchiveDetail::ArchiveKind::Dynamic : ArchiveDetail::ArchiveKind::Static);
    return ArchiveDetail::WritePayload(false, Kind, EstBytes, [&](std::FILE* File) {
        const uint32_t Count = static_cast<uint32_t>(Commands.size());
        if (!ArchiveDetail::WritePod(File, Count)) return false;
        for (const auto& Cmd : Commands) {
            if (!ArchiveDetail::WritePackedCommand(File, Cmd)) return false;
        }
        return true;
    });
}

SharedCommands RestoreArchivedCommands(uint64_t Token) {
    return ArchiveDetail::ReadPayload(Token, false, [](std::FILE* File) -> SharedCommands {
        uint32_t Count = 0u;
        if (!ArchiveDetail::ReadPod(File, Count)) return nullptr;
        auto Out = std::make_shared<std::vector<RecordedCommand>>(Count);
        for (uint32_t I = 0u; I < Count; ++I) {
            if (!ArchiveDetail::ReadPackedCommand(File, (*Out)[I])) return nullptr;
        }
        return Out;
    });
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
