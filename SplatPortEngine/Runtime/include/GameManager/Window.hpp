#pragma once

// Owns the SDL platform window. GX2 HLE calls in, never the reverse.
namespace SplatPortEngine::Runtime::GameManager {

bool OpenPlatformWindow();
void ClosePlatformWindow();

void* SdlWindowHandle();
bool IsWindowThread();
bool IsBorderlessWindow();
bool IsWindowFullscreen();

void SetWindowFullscreen(bool Full);
void SetWindowBorderless(bool On);
void ApplyScreenMode(int Mode);
void UpdateWindowTitle();
void SyncOverlayMouseMode();

} // namespace SplatPortEngine::Runtime::GameManager
