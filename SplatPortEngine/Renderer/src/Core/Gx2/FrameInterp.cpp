#include "Gx2/FrameInterp.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Ui/DisplaySettings.hpp"

#include <atomic>

namespace SplatPortEngine::Renderer::Gx2::FrameInterp {

namespace Detail {
std::atomic<bool> Wanted{false};
std::atomic<bool> PlazaMode{false};
} // namespace Detail

void SetWanted(bool Wanted) {
    Detail::Wanted.store(Wanted && IsModeEnabled(), std::memory_order_relaxed);
}

bool IsModeEnabled() {
    const auto& Cfg = Ui::GetDisplayConfig();
    return Cfg.Fps120.load(std::memory_order_relaxed) || Cfg.Fps180.load(std::memory_order_relaxed);
}

void SetPlazaMode(bool Plaza) {
    Detail::PlazaMode.store(Plaza, std::memory_order_relaxed);
}

bool IsPlazaMode() {
    return Detail::PlazaMode.load(std::memory_order_relaxed);
}

void NoteFrameDraw() {}
void SetQueryPollHook(void (*)()) {}

bool IsCapturing() {
    return false;
}
bool IsReplaying() {
    return false;
}
void KeepWork(std::unique_ptr<AsyncWork>) {}
void BeginDrawUnit(uint64_t, bool) {}
bool IsReplayDrawKnown() {
    return false;
}
void AddBusyNs(uint64_t) {}

void RecordUniformWords(unsigned, const void*, size_t) {}
void RecordUniformBank(unsigned, unsigned, const void*, size_t) {}

void BeginPresent() {}
void BeforeQueueItem() {}

bool ReplayUniformWords(unsigned, void*, size_t) {
    return false;
}
const uint8_t* ReplayUniformBank(unsigned, unsigned, size_t) {
    return nullptr;
}

bool OnFrameComplete(unsigned) {
    return false;
}
void Service() {}
uint64_t DeadlineNs() {
    return 0;
}

void SetScanHoldHooks(void (*)(unsigned), void (*)(unsigned), void (*)(), void (*)(unsigned), void (*)()) {}

} // namespace SplatPortEngine::Renderer::Gx2::FrameInterp
