#include "Core/Gx2/WriteWatchDetail.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

std::atomic<uint64_t> GlobalWatchBatchId{0};
thread_local uint64_t ThreadWatchBatchId{0};
WriteReplayCheckFn ReplayCheckHook{nullptr};
WriteObserverInstallerFn ObserverInstallerHook{nullptr};

bool WriteWatchReuseEnabled() {
    static const bool Enabled = [] {
        std::string Value = Utils::GetEnv("SPLAT_WRITE_WATCH_REUSE");
        if (Value.empty()) Value = Utils::GetEnv("RBREW_WRITE_WATCH_REUSE");
        return !(Value == "0");
    }();
    return Enabled;
}

} // namespace Detail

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

void NotifyGuestRegionWrite(uint32_t, uint32_t) noexcept {}

void WriteWatchBeginBatch() {
    if (!Detail::WriteWatchReuseEnabled()) return;
    Detail::ThreadWatchBatchId = Detail::GlobalWatchBatchId.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

uint64_t WriteGeneration(const uint8_t*, uint32_t, uint32_t) {
    return WriteUntracked;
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
