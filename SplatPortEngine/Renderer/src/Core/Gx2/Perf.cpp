#include "Gx2/Perf.hpp"
#include "Utils.hpp"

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
void (*PerfDetailCallback)(FILE* File, unsigned Frames){nullptr};

std::vector<PerfNameEntry>& NamesRegistry() {
    static std::vector<PerfNameEntry> Names;
    return Names;
}

FILE* PerfOutputFile() {
    static FILE* File = [] {
        std::string Path = Utils::GetEnv("SPLAT_PERF");
        return !Path.empty() ? std::fopen(Path.c_str(), "a") : nullptr;
    }();
    return File;
}

const char* ByteSlotName(PerfBytes Slot) {
    switch (Slot) {
    case PerfBytes::TexHash: return "tex_hash";
    case PerfBytes::ShaderKey: return "shader_key";
    case PerfBytes::Vertex: return "vertex";
    case PerfBytes::Index: return "index";
    case PerfBytes::UniformBlock: return "ubo";
    default: return "";
    }
}

} // namespace Detail

std::array<std::atomic<uint64_t>, PerfSlotCount> PerfNs{};
std::array<std::atomic<uint64_t>, PerfSlotCount> PerfCalls{};
std::array<std::atomic<uint64_t>, PerfByteSlotCount> PerfByteCounters{};
std::array<std::atomic<uint64_t>, PerfSlotCount> PerfLastNs{};
std::array<PerfFunctionSnapshot, 8> PerfLastTopDl{};
std::atomic<uint64_t> FrameEpoch{1};
std::atomic<uint64_t> GpuDrawCount{0};
std::atomic<uint64_t> PerfLastGpuDraws{0};
std::atomic<bool> PerfLiveEnabled{false};
std::atomic<bool> PerfAnyEnabled{Detail::PerfOutputFile() != nullptr};
std::atomic<bool> SimplePerfLiveEnabled{false};
thread_local uint64_t ThreadPerfWaitNs{0};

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
    const bool HasFile = Detail::PerfOutputFile() != nullptr;
    if (On && HasFile) On = false;
    PerfLiveEnabled.store(On, std::memory_order_relaxed);
    PerfAnyEnabled.store(HasFile || On, std::memory_order_relaxed);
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

void RecordPerfBytes(PerfBytes Slot, uint64_t Bytes) {
    if (IsPerfEnabled()) PerfByteCounters[static_cast<size_t>(Slot)].fetch_add(Bytes, std::memory_order_relaxed);
}

void RecordPerfCount(PerfSlot Slot) {
    if (IsPerfEnabled()) PerfCalls[static_cast<size_t>(Slot)].fetch_add(1u, std::memory_order_relaxed);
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

uint64_t PerfNowNs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void SetPerfDetailCallback(void (*Callback)(FILE* File, unsigned Frames)) {
    Detail::PerfDetailCallback = Callback;
}

void FlushPerfFrame() {
    FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    PerfLastGpuDraws.store(GpuDrawCount.exchange(0u, std::memory_order_relaxed), std::memory_order_relaxed);
    if (!IsPerfEnabled()) return;

    FILE* File = Detail::PerfOutputFile();
    if (!File) {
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
        return;
    }

    using Clock = std::chrono::steady_clock;
    static const Clock::time_point First = Clock::now();
    static Clock::time_point Last = First;
    static unsigned Frames = 0u;
    static uint64_t FrameWaitStart = ThreadPerfWaitNs;
    if (++Frames < 120u) return;

    const auto Now = Clock::now();
    const double WallMs = std::chrono::duration<double, std::milli>(Now - Last).count();
    PerfNs[static_cast<size_t>(PerfSlot::FrameWait)].fetch_add(ThreadPerfWaitNs - FrameWaitStart,
                                                               std::memory_order_relaxed);
    PerfCalls[static_cast<size_t>(PerfSlot::FrameWait)].fetch_add(Frames, std::memory_order_relaxed);
    FrameWaitStart = ThreadPerfWaitNs;

    std::fprintf(File, "[perf] t=%.0fs %.1f fps, %.2f ms/frame |", std::chrono::duration<double>(Now - First).count(),
                 Frames * 1000.0 / WallMs, WallMs / Frames);
    for (size_t I = 0u; I < PerfSlotCount; ++I) {
        const uint64_t Ns = PerfNs[I].exchange(0u);
        const uint64_t Calls = PerfCalls[I].exchange(0u);
        std::fprintf(File, " %s %.2fms/%llu", PerfSlotName(static_cast<PerfSlot>(I)), Ns / 1e6 / Frames,
                     static_cast<unsigned long long>(Calls / Frames));
    }
    std::fprintf(File, " | KiB/frame");
    for (size_t I = 0u; I < PerfByteSlotCount; ++I) {
        std::fprintf(File, " %s %.0f", Detail::ByteSlotName(static_cast<PerfBytes>(I)),
                     PerfByteCounters[I].exchange(0u) / 1024.0 / Frames);
    }
    std::fprintf(File, "\n");
    if (Detail::PerfDetailCallback) Detail::PerfDetailCallback(File, Frames);
    std::fflush(File);
    Frames = 0u;
    Last = Now;
}

} // namespace SplatPortEngine::Renderer::Gx2
