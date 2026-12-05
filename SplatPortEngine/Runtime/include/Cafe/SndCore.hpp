#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

void RegisterSndCore(CPUState* Cpu);
void SndCoreShutdown();
void SndCoreRenderFrames(float* Output, uint32_t Frames);
int SndCoreListPlaybackDevices();
bool SndCorePlaybackStatus(uint64_t* Frames, uint64_t* SignalFrames);

} // namespace SplatPortEngine::Runtime::Cafe
