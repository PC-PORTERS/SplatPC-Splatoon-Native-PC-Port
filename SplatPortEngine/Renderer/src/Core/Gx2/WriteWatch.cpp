#include "Core/Gx2/WriteWatchDetail.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

std::atomic<uint64_t> GlobalWatchBatchId{0};
thread_local uint64_t ThreadWatchBatchId{0};
WriteReplayCheckFn ReplayCheckHook{nullptr};
WriteObserverInstallerFn ObserverInstallerHook{nullptr};

std::atomic<bool> GuestWriteActive{false};
std::atomic<uint64_t> GlobalGuestWriteEpoch{0};
std::atomic<uint64_t> GlobalGuestWriteSeq{0};
std::atomic<uint32_t> NextGuestWriterTag{1};
constexpr uint32_t GuestWritePageShift = 14u; // 16 KiB pages reduce false sharing vs 64 KiB (2 MiB table).
constexpr size_t GuestWritePageCount = size_t(1u) << (32u - GuestWritePageShift);
std::array<std::atomic<uint64_t>, GuestWritePageCount> PageGuestWriteSeq{};

static uint64_t MixPageStamp(uint32_t Page, uint64_t Val) noexcept {
    uint64_t H = Val ^ (uint64_t(Page) * 0x9E3779B97F4A7C15ull);
    H ^= H >> 33;
    H *= 0xFF51AFD7ED558CCDull;
    return H ^ (H >> 33);
}

bool WriteWatchReuseEnabled() {
    static const bool Enabled = [] {
        std::string Value = Utils::GetEnv("SPLAT_WRITE_WATCH_REUSE");
        return !(Value == "0");
    }();
    return Enabled;
}

void RecordGuestRegionWrite(uint32_t Address, uint32_t Size) noexcept {
    if (!Size) return;
    GlobalGuestWriteSeq.fetch_add(1u, std::memory_order_release);
    if (Size >= 0x40000000u) {
        GlobalGuestWriteEpoch.fetch_add(1u, std::memory_order_release);
        return;
    }
    thread_local uint64_t LocalTag = (uint64_t(NextGuestWriterTag.fetch_add(1u, std::memory_order_relaxed)) & 0xFFFFu)
                                     << 48;
    thread_local uint64_t LocalSeq = 0u;
    const uint64_t Stamp = LocalTag | (++LocalSeq & 0x0000FFFFFFFFFFFFull);
    const uint32_t First = Address >> GuestWritePageShift;
    const uint32_t Last = static_cast<uint32_t>(std::min<uint64_t>(uint64_t(Address) + Size - 1ull, 0xFFFFFFFFull) >>
                                                GuestWritePageShift);
    for (uint32_t Page = First; Page <= Last; ++Page) PageGuestWriteSeq[Page].store(Stamp, std::memory_order_release);
}

} // namespace Detail

void EnableGuestWriteTracking(bool Enabled) noexcept {
    Detail::GuestWriteActive.store(Enabled, std::memory_order_release);
}

uint64_t GuestWriteGeneration(uint32_t Addr, uint32_t Size) noexcept {
    uint64_t H = Detail::GlobalGuestWriteEpoch.load(std::memory_order_acquire) * 0xBF58476D1CE4E5B9ull;
    if (!Size || Size >= 0x40000000u) return H;
    const uint32_t First = Addr >> Detail::GuestWritePageShift;
    const uint32_t Last = static_cast<uint32_t>(std::min<uint64_t>(uint64_t(Addr) + Size - 1ull, 0xFFFFFFFFull) >>
                                                Detail::GuestWritePageShift);
    for (uint32_t Page = First; Page <= Last; ++Page) {
        H ^= Detail::MixPageStamp(Page, Detail::PageGuestWriteSeq[Page].load(std::memory_order_acquire));
    }
    return H;
}

uint64_t WriteWatchBatchId() {
    return Detail::ThreadWatchBatchId;
}

void WriteWatchEndBatch() {
    Detail::ThreadWatchBatchId = 0u;
}

void SetWriteWatchHooks(WriteReplayCheckFn ReplayCheck, WriteObserverInstallerFn ObserverInstaller) {
    Detail::ReplayCheckHook = ReplayCheck;
    Detail::ObserverInstallerHook = ObserverInstaller;
}

#if !defined(_WIN32)

void NotifyGuestRegionWrite(uint32_t Address, uint32_t Size) noexcept {
    Detail::RecordGuestRegionWrite(Address, Size);
}

void WriteWatchBeginBatch() {
    if (!Detail::WriteWatchReuseEnabled()) return;
    Detail::ThreadWatchBatchId = Detail::GlobalWatchBatchId.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

void WriteGenerations(const uint8_t* Mem, WriteRange* Ranges, uint32_t Count) {
    if (!Ranges) return;
    for (uint32_t I = 0u; I < Count; ++I) {
        Ranges[I].Generation = WriteGeneration(Mem, Ranges[I].Address, Ranges[I].Size);
    }
}

uint64_t WriteQueryCount() {
    return 0u;
}

WriteWatchStats GetWriteWatchStats() {
    return {};
}

bool WriteWatchWrittenPages(const uint8_t*, uint64_t Size, std::vector<uint64_t>& Pages) {
    Pages.assign(size_t((Size / Detail::WritePageSize + 64u) / 64u), 0u);
    return false;
}

bool WriteWatchPending(const uint8_t*, uint32_t, uint32_t) {
    return false;
}

#endif

} // namespace SplatPortEngine::Renderer::Gx2
