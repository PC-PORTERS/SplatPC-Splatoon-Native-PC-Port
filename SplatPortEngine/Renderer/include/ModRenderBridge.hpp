#pragma once

#include "SplatModApi.hpp"

#include <cstdint>
#include <functional>

namespace SplatPortEngine::Renderer {

// Thread-safe bridge forwarding Vulkan lifecycle, draw, and post-process events to a registered native mod.
class ModRenderBridge {
public:
    static SplatModHookHandle RegisterCallbacks(const SplatModRenderCallbacks& Callbacks, void* User);
    static bool UnregisterCallbacks(SplatModHookHandle Handle);
    static void Clear();

    static void SetDeferCleanupHook(void (*Hook)(std::function<void()> Fn));
    static bool DeferAfterCurrentGpuWork(std::function<void()> Fn);

    static void NotifyInit(const SplatModVulkanContext& Context);
    static bool NotifyPreDraw(const SplatModDrawInfo& DrawInfo);
    static void NotifyPostDraw(const SplatModDrawInfo& DrawInfo);
    static void NotifyPostProcess(const SplatModPostProcessInfo& Info);
    static bool NotifyPresent(const SplatModPresentInfo& Info, SplatModPresentOutput& Out);
    static void NotifyShutdown();
    static bool HasActiveCallbacks();
    static bool HasPresentCallbacks();
};

} // namespace SplatPortEngine::Renderer
