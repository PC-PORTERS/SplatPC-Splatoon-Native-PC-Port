#pragma once

struct CPUState;

namespace SplatPortEngine::Runtime::Hooks {

void InstallBranchTables(CPUState* Cpu);
void InstallBroadcastGuard();
void InstallCameraStabilityHooks();
void InstallPlazaFrameRateHook();

} // namespace SplatPortEngine::Runtime::Hooks
