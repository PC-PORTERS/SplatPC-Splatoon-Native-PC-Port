#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

enum class PerfSlot : unsigned {
    Draw = 0,
    Shader,
    Vertex,
    Uniform,
    Texture,
    DisplayList,
    Present,
    Vsync,
    TexUpload,
    TexReadback,
    TexScan,
    TexNew,
    TexInvalidated,
    TexHash,
    ShaderKey,
    Index,
    Invalidate,
    SubmitWait,
    RenderBusy,
    FrameWait,
    GpuQuery,
    AudioRender,
    AudioMix,
    AudioCallbacks,
    AudioVoiceWait,
    Pipeline,
    Stage,
    Count
};

struct PerfFunctionSnapshot {
    uintptr_t Key{0};
    uint64_t Ns{0};
    uint64_t Calls{0};
};

inline constexpr size_t PerfSlotCount = static_cast<size_t>(PerfSlot::Count);

extern std::array<std::atomic<uint64_t>, PerfSlotCount> PerfNs;
extern std::array<std::atomic<uint64_t>, PerfSlotCount> PerfLastNs;
extern std::array<PerfFunctionSnapshot, 8> PerfLastTopDl;
extern std::atomic<uint64_t> FrameEpoch;
extern std::atomic<uint64_t> GpuDrawCount;
extern std::atomic<uint64_t> PerfLastGpuDraws;
extern std::atomic<bool> PerfLiveEnabled;

const char* PerfSlotName(PerfSlot Slot);
void SetPerfLive(bool On);
void SetSimplePerfLive(bool On);
inline bool IsPerfEnabled() {
    return PerfLiveEnabled.load(std::memory_order_relaxed);
}
bool IsRenderBusyEnabled();
void CountGpuDraw();
void RecordPerfFunction(unsigned Table, const void* Fn, uint64_t Ns);
void RegisterPerfName(const void* Fn, const char* Name);
const char* PerfFunctionName(uintptr_t Key);
void FlushPerfFrame();

class PerfScope {
public:
    explicit PerfScope(PerfSlot SlotValue) : Slot(SlotValue), Active(IsPerfEnabled()) {
        if (Active) [[unlikely]]
            Start = std::chrono::steady_clock::now();
    }
    ~PerfScope() {
        if (Active) [[unlikely]]
            Stop();
    }

    PerfScope(const PerfScope&) = delete;
    PerfScope& operator=(const PerfScope&) = delete;

    void Stop() {
        if (!Active) return;
        Active = false;
        const auto Elapsed =
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - Start).count();
        const auto Idx = static_cast<size_t>(Slot);
        PerfNs[Idx].fetch_add(static_cast<uint64_t>(Elapsed), std::memory_order_relaxed);
    }

private:
    PerfSlot Slot;
    bool Active{false};
    std::chrono::steady_clock::time_point Start{};
};

} // namespace SplatPortEngine::Renderer::Gx2
