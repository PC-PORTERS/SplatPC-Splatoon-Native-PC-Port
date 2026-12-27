#include "Gx2/Perf.hpp"

#include <algorithm>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

struct PerfNameEntry {
    uintptr_t Fn{0};
    const char* Name{nullptr};
};

std::atomic<uintptr_t> PerfFunctionKeys[2][256]{};
std::atomic<uint64_t> PerfFunctionNs[2][256]{};
std::atomic<uint64_t> PerfFunctionCalls[2][256]{};

std::vector<PerfNameEntry>& NamesRegistry() {
    static std::vector<PerfNameEntry> Names;
    return Names;
}

} // namespace Detail

std::array<std::atomic<uint64_t>, PerfSlotCount> PerfNs{};
std::array<std::atomic<uint64_t>, PerfSlotCount> PerfLastNs{};
std::array<PerfFunctionSnapshot, 8> PerfLastTopDl{};
std::atomic<uint64_t> FrameEpoch{1};
std::atomic<uint64_t> GpuDrawCount{0};
std::atomic<uint64_t> PerfLastGpuDraws{0};
std::atomic<bool> PerfLiveEnabled{false};
std::atomic<bool> SimplePerfLiveEnabled{false};

const char* PerfSlotName(PerfSlot Slot) {
    static constexpr const char* Names[PerfSlotCount] = {
        "draw",     "shader",       "vertex",          "uniform",         "texture",
        "dlist",    "present",      "vsync",           "tex_upload",      "tex_readback",
        "tex_scan", "tex_new",      "tex_invalidated", "tex_hash",        "shader_key",
        "index",    "invalidate",   "submit_wait",     "render_busy",     "frame_wait",
        "gl_query", "audio_render", "audio_mix",       "audio_callbacks", "audio_voice_wait",
        "pipeline", "stage"};
    const auto Idx = static_cast<size_t>(Slot);
    return Idx < PerfSlotCount ? Names[Idx] : "unknown";
}

void SetPerfLive(bool On) {
    PerfLiveEnabled.store(On, std::memory_order_relaxed);
}

void SetSimplePerfLive(bool On) {
    SimplePerfLiveEnabled.store(On, std::memory_order_relaxed);
}

bool IsRenderBusyEnabled() {
    return IsPerfEnabled() || SimplePerfLiveEnabled.load(std::memory_order_relaxed);
}

void CountGpuDraw() {
    GpuDrawCount.fetch_add(1u, std::memory_order_relaxed);
}

void RegisterPerfName(const void* Fn, const char* Name) {
    if (!Fn || !Name) return;
    Detail::NamesRegistry().push_back({reinterpret_cast<uintptr_t>(Fn), Name});
}

const char* PerfFunctionName(uintptr_t Key) {
    if (Key == 1u) return "UniformWords";
    for (const auto& Entry : Detail::NamesRegistry()) {
        if (Entry.Fn == Key) return Entry.Name;
    }
    return nullptr;
}

void RecordPerfFunction(unsigned Table, const void* Fn, uint64_t Ns) {
    const unsigned SafeTable = Table & 1u;
    const auto Key = Fn ? reinterpret_cast<uintptr_t>(Fn) : uintptr_t(1u);
    for (unsigned Probe = 0u, I = unsigned(Key >> 4) % 256u; Probe < 256u; ++Probe, I = (I + 1u) % 256u) {
        uintptr_t Seen = Detail::PerfFunctionKeys[SafeTable][I].load(std::memory_order_acquire);
        if (Seen == 0u && Detail::PerfFunctionKeys[SafeTable][I].compare_exchange_strong(Seen, Key)) Seen = Key;
        if (Seen != Key) continue;
        Detail::PerfFunctionNs[SafeTable][I].fetch_add(Ns, std::memory_order_relaxed);
        Detail::PerfFunctionCalls[SafeTable][I].fetch_add(1u, std::memory_order_relaxed);
        return;
    }
}

void FlushPerfFrame() {
    FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    PerfLastGpuDraws.store(GpuDrawCount.exchange(0u, std::memory_order_relaxed), std::memory_order_relaxed);
    const bool FullPerf = IsPerfEnabled();
    if (!FullPerf && !IsRenderBusyEnabled()) return;

    if (!FullPerf) {
        constexpr size_t BusyIdx = static_cast<size_t>(PerfSlot::RenderBusy);
        PerfLastNs[BusyIdx].store(PerfNs[BusyIdx].exchange(0u, std::memory_order_relaxed), std::memory_order_relaxed);
        return;
    }

    for (size_t I = 0u; I < PerfSlotCount; ++I) {
        PerfLastNs[I].store(PerfNs[I].exchange(0u, std::memory_order_relaxed), std::memory_order_relaxed);
    }
    std::vector<PerfFunctionSnapshot> Rows;
    Rows.reserve(32u);
    for (size_t I = 0u; I < 256u; ++I) {
        if (const uintptr_t Key = Detail::PerfFunctionKeys[0][I].load(std::memory_order_relaxed)) {
            const uint64_t Ns = Detail::PerfFunctionNs[0][I].exchange(0u, std::memory_order_relaxed);
            const uint64_t Calls = Detail::PerfFunctionCalls[0][I].exchange(0u, std::memory_order_relaxed);
            if (Ns > 0u) Rows.push_back({Key, Ns, Calls});
        }
    }
    std::sort(Rows.begin(), Rows.end(),
              [](const PerfFunctionSnapshot& A, const PerfFunctionSnapshot& B) { return A.Ns > B.Ns; });
    for (size_t I = 0u; I < PerfLastTopDl.size(); ++I) {
        PerfLastTopDl[I] = (I < Rows.size()) ? Rows[I] : PerfFunctionSnapshot{};
    }
}

} // namespace SplatPortEngine::Renderer::Gx2
