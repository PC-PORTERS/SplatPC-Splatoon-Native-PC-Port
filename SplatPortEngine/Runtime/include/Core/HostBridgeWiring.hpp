#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Renderer::Ui {
class SubSettingRegistry;
}

namespace SplatPortEngine::Runtime {

void InstallRendererHostBridge();
void RegisterRuntimeSubSettings(Renderer::Ui::SubSettingRegistry& Registry);
void RegisterDefaultMenuTabs();
void SyncStartupLoginModal();
void InstallWriteWatchIntegration(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime
