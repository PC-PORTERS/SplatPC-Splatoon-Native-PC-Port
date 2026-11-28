#pragma once

#include "SplatModApi.hpp"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstdint>

union SDL_Event;
struct SDL_Window;
struct ImDrawData;

namespace SplatPortEngine::Renderer::Ui {

void ProcessSdlEvent(const SDL_Event& Event);
bool HandleMenuSdlEvent(const SDL_Event& Event);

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

SplatModHookHandle RegisterMenuPage(const char* Title, SplatModMenuPageCallback Draw, SplatModMenuStatusCallback Status,
                                    void* User);
bool UnregisterMenuPage(SplatModHookHandle Handle);

SplatModHookHandle RegisterSettingsTab(const char* Title, SplatModMenuPageCallback Draw,
                                       SplatModMenuStatusCallback Status, void* User);
bool UnregisterSettingsTab(SplatModHookHandle Handle);
void OpenSettingsTab(const char* Title);
void ToggleSettingsTab(const char* Title);

void SetStartupModal(SplatModMenuPageCallback Draw, void* User, bool Active);
bool IsStartupModalActive();
bool ConsumeStartupModalChanged();
void SetGameDisplayTitle(const char* Title);

bool EnsureOverlayReady(SDL_Window* Window, VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device,
                        uint32_t QueueFamily, VkQueue Queue, VkFormat Format, uint32_t ImageCount);
ImDrawData* BeginOverlayFrame(VkExtent2D Extent);
void RenderOverlayDrawData(ImDrawData* DrawData, VkCommandBuffer Cb, VkImage Target, VkImageView TargetView,
                           VkExtent2D Extent);
void ShutdownOverlay();

} // namespace SplatPortEngine::Renderer::Ui
