#pragma once

// Pumps SDL events, forwards them to mods/overlay, presents frames.
namespace SplatPortEngine::Runtime::GameManager {

[[noreturn]] void CloseRequested();
void PumpWindowMessages();
void PollPlatformEvents();
void PresentToWindow(bool GamepadMode);

} // namespace SplatPortEngine::Runtime::GameManager
