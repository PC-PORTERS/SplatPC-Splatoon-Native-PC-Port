#pragma once

#include "SplatModApi.hpp"

#include <cstdint>

union SDL_Event;
struct SDL_Window;

namespace SplatPortEngine::Renderer::Ui {

void ProcessSdlEvent(const SDL_Event& Event);
bool HandleMenuSdlEvent(const SDL_Event& Event);
void FeedReplayVpadButtons(uint32_t Buttons);

void SetInputCaptureActive(bool Active);
bool IsInputCaptureActive();
bool PollCapturedSdlEvent(SDL_Event& OutEvent);

void SetMenuOpen(bool Open);
bool IsMenuOpen();
bool ConsumeMenuChanged();
bool DoesMenuBlockInput(bool AnyInputHeld);

bool ConsumeFullscreenRequest(bool& OutFullscreen);
bool ConsumeBorderlessRequest(bool& OutBorderless);
bool ConsumeQuitRequest();
void NoteFullscreenState(bool Fullscreen);
void NoteBorderlessState(bool Borderless);

void SetPerfOverlayVisible(bool Visible);
bool IsPerfOverlayVisible();
bool ConsumePerfVisibilityChanged();

void SetSimpleOverlayVisible(bool Visible);
bool IsSimpleOverlayVisible();
bool ConsumeSimpleOverlayChanged();

void OpenQuitConfirmation();
bool IsQuitConfirmationOpen();

using SettingsTabStatusCallback = const char* (*)(void* User);

SplatModHookHandle RegisterMenuPage(const char* Title, SplatModMenuPageCallback Draw, void* User,
                                    const char* Owner = nullptr);
bool UnregisterMenuPage(SplatModHookHandle Handle);

SplatModHookHandle RegisterSettingsTab(const char* Title, SplatModMenuPageCallback Draw,
                                       SettingsTabStatusCallback Status, void* User);
bool UnregisterSettingsTab(SplatModHookHandle Handle);
void OpenSettingsTab(const char* Title);
void ToggleSettingsTab(const char* Title);
void OpenModPage(SplatModHookHandle PageHandle);

void SetStartupModal(SplatModMenuPageCallback Draw, void* User, bool Active);
bool IsStartupModalActive();
bool ConsumeStartupModalChanged();
void SetGameDisplayTitle(const char* Title);

} // namespace SplatPortEngine::Renderer::Ui
