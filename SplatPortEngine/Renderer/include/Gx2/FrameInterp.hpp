#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace SplatPortEngine::Renderer::Gx2 {

class AsyncWork;

namespace FrameInterp {

void SetWanted(bool Wanted);
bool IsModeEnabled();
void SetPlazaMode(bool Plaza);
bool IsPlazaMode();
void NoteFrameDraw();
void SetQueryPollHook(void (*PollCompleted)());

inline bool IsCapturing() {
    return false;
}
inline bool IsReplaying() {
    return false;
}
void KeepWork(std::unique_ptr<AsyncWork> Work);
void BeginDrawUnit(uint64_t Key, bool Transparent = false);
bool IsReplayDrawKnown();
void AddBusyNs(uint64_t Ns);

void RecordUniformWords(unsigned Stage, const void* Data, size_t Size);
void RecordUniformBank(unsigned Stage, unsigned Bank, const void* Data, size_t Size);

void BeginPresent();
void BeforeQueueItem();

bool ReplayUniformWords(unsigned Stage, void* OutData, size_t Size);
const uint8_t* ReplayUniformBank(unsigned Stage, unsigned Bank, size_t Size);

bool OnFrameComplete(unsigned ScanIndex);
void Service();
uint64_t DeadlineNs();

void SetScanHoldHooks(void (*Hold)(unsigned ScanIndex), void (*PresentScan)(unsigned ScanIndex), void (*PresentHeld)(),
                      void (*KeepMid)(unsigned ScanIndex), void (*PresentMid)());

} // namespace FrameInterp

} // namespace SplatPortEngine::Renderer::Gx2
