#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"
#include "Ui/DisplaySettings.hpp"

#include <SDL3/SDL_vulkan.h>

#include <algorithm>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

SwapchainState& GetSwapState() {
    static SwapchainState State;
    return State;
}

void DestroySwapchainObjects(bool KeepHandle) {
    const VkDevice Device = GetDevice();
    if (Device == VK_NULL_HANDLE) return;
    auto& S = GetSwapState();
    for (VkSemaphore Sem : S.Rendered) vkDestroySemaphore(Device, Sem, nullptr);
    S.Rendered.clear();
    for (VkImageView View : S.Views) {
        if (View != VK_NULL_HANDLE) vkDestroyImageView(Device, View, nullptr);
    }
    S.Views.clear();
    S.Images.clear();
    if (!KeepHandle && S.Handle != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(Device, S.Handle, nullptr);
        S.Handle = VK_NULL_HANDLE;
    }
}

} // namespace Detail

bool HasSwapchainSurface() {
    return GetSurface() != VK_NULL_HANDLE;
}
uint64_t GetPresentCount() {
    return Detail::GetSwapState().PresentCount;
}
VkPresentModeKHR GetPresentMode() {
    return Detail::GetSwapState().Mode;
}

void DestroySwapchain() {
    Detail::DestroySwapchainObjects(false);
    auto& S = Detail::GetSwapState();
    const VkDevice Device = GetDevice();
    for (VkSemaphore& Sem : S.Acquired) {
        if (Sem != VK_NULL_HANDLE) {
            vkDestroySemaphore(Device, Sem, nullptr);
            Sem = VK_NULL_HANDLE;
        }
    }
    S.LastPresent.clear();
    S.LastPresentWidth = 0u;
    S.LastPresentHeight = 0u;
    S.CapturePresents = false;
}

bool CreateOrRecreateSwapchain() {
    const VkSurfaceKHR Surface = GetSurface();
    SDL_Window* Window = GetWindow();
    const VkPhysicalDevice Physical = GetPhysicalDevice();
    const VkDevice Device = GetDevice();
    if (Surface == VK_NULL_HANDLE || !Window) return false;

    int W = 0;
    int H = 0;
    SDL_GetWindowSizeInPixels(Window, &W, &H);
    VkSurfaceCapabilitiesKHR Caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(Physical, Surface, &Caps) != VK_SUCCESS) return false;
    VkExtent2D Extent = Caps.currentExtent;
    if (Extent.width == UINT32_MAX) {
        Extent.width = std::clamp(uint32_t(std::max(W, 0)), Caps.minImageExtent.width, Caps.maxImageExtent.width);
        Extent.height = std::clamp(uint32_t(std::max(H, 0)), Caps.minImageExtent.height, Caps.maxImageExtent.height);
    }
    if (Extent.width == 0u || Extent.height == 0u) return false;

    uint32_t Count = 0u;
    vkGetPhysicalDeviceSurfaceFormatsKHR(Physical, Surface, &Count, nullptr);
    std::vector<VkSurfaceFormatKHR> Formats(Count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(Physical, Surface, &Count, Formats.data());
    VkSurfaceFormatKHR Chosen =
        Formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : Formats[0];
    for (const auto& F : Formats) {
        if ((F.format == VK_FORMAT_B8G8R8A8_UNORM || F.format == VK_FORMAT_R8G8B8A8_UNORM) &&
            F.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            Chosen = F;
            break;
        }
    }

    vkGetPhysicalDeviceSurfacePresentModesKHR(Physical, Surface, &Count, nullptr);
    std::vector<VkPresentModeKHR> Modes(Count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(Physical, Surface, &Count, Modes.data());
    auto HasMode = [&](VkPresentModeKHR M) { return std::find(Modes.begin(), Modes.end(), M) != Modes.end(); };

    const bool Gsync = Ui::GetDisplayConfig().Gsync.load(std::memory_order_relaxed);
    VkPresentModeKHR Mode = VK_PRESENT_MODE_FIFO_KHR;
    std::string Forced = Utils::GetEnv("SPLAT_VK_PRESENT_MODE");
    if (Forced.empty()) Forced = Utils::GetEnv("RBREW_VK_PRESENT_MODE");
    if (Forced == "immediate" && HasMode(VK_PRESENT_MODE_IMMEDIATE_KHR))
        Mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    else if (Forced == "mailbox" && HasMode(VK_PRESENT_MODE_MAILBOX_KHR))
        Mode = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (Gsync && HasMode(VK_PRESENT_MODE_IMMEDIATE_KHR))
        Mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    else if (HasMode(VK_PRESENT_MODE_MAILBOX_KHR))
        Mode = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (HasMode(VK_PRESENT_MODE_IMMEDIATE_KHR))
        Mode = VK_PRESENT_MODE_IMMEDIATE_KHR;

    uint32_t Images = std::max(3u, Caps.minImageCount);
    if (Caps.maxImageCount != 0u) Images = std::min(Images, Caps.maxImageCount);

    auto& S = Detail::GetSwapState();
    VkSwapchainCreateInfoKHR Info{};
    Info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    Info.surface = Surface;
    Info.minImageCount = Images;
    Info.imageFormat = Chosen.format;
    Info.imageColorSpace = Chosen.colorSpace;
    Info.imageExtent = Extent;
    Info.imageArrayLayers = 1u;
    Info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if ((Caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0u) {
        Info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    Info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    Info.preTransform = Caps.currentTransform;
    Info.compositeAlpha =
        (Caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
            : static_cast<VkCompositeAlphaFlagBitsKHR>(Caps.supportedCompositeAlpha & -Caps.supportedCompositeAlpha);
    Info.presentMode = Mode;
    Info.clipped = VK_TRUE;
    Info.oldSwapchain = S.Handle;

    VkSwapchainKHR Created = VK_NULL_HANDLE;
    if (vkCreateSwapchainKHR(Device, &Info, nullptr, &Created) != VK_SUCCESS) return false;
    Detail::DestroySwapchainObjects(false);
    S.Handle = Created;
    S.Format = Chosen.format;
    S.Extent = Extent;
    S.Mode = Mode;
    S.Gsync = Gsync;

    vkGetSwapchainImagesKHR(Device, Created, &Count, nullptr);
    S.Images.resize(Count);
    vkGetSwapchainImagesKHR(Device, Created, &Count, S.Images.data());

    VkSemaphoreCreateInfo SemInfo{};
    SemInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    S.Rendered.resize(Count);
    for (VkSemaphore& Sem : S.Rendered) vkCreateSemaphore(Device, &SemInfo, nullptr, &Sem);
    for (VkSemaphore& Sem : S.Acquired) {
        if (Sem == VK_NULL_HANDLE) vkCreateSemaphore(Device, &SemInfo, nullptr, &Sem);
    }
    return true;
}

bool SetCapturePresents(bool Enable) {
    auto& S = Detail::GetSwapState();
    const bool Prev = S.CapturePresents;
    S.CapturePresents = Enable;
    return Prev;
}

bool GetLastPresent(std::vector<uint8_t>& OutRgba, uint32_t& OutWidth, uint32_t& OutHeight) {
    const auto& S = Detail::GetSwapState();
    if (S.LastPresent.empty()) return false;
    OutRgba = S.LastPresent;
    OutWidth = S.LastPresentWidth;
    OutHeight = S.LastPresentHeight;
    return true;
}

} // namespace SplatPortEngine::Renderer::Vulkan
