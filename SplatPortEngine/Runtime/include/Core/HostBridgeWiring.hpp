#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime {

void InstallRendererHostBridge();
void RegisterDefaultMenuTabs();
void SyncStartupLoginModal();
void InstallWriteWatchIntegration(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime
