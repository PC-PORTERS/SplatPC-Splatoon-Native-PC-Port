#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Gx2/Perf.hpp"
#include "HostBridge.hpp"
#include "Utils.hpp"

#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

bool LoadImGuiVulkanFunctions(VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device);
void ClearImGuiMappedRanges();

static void CheckVkResult(VkResult Res) {
    if (Res != VK_SUCCESS) Utils::TraceLog(Utils::LogLevel::Error, "imgui", "Vulkan error %d", static_cast<int>(Res));
}

} // namespace Detail

bool EnsureOverlayReady(SDL_Window* Window, VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device,
                        uint32_t QueueFamily, VkQueue Queue, VkFormat Format, uint32_t ImageCount) {
    auto& S = Detail::GetOverlayState();
    if (S.Ready && S.Format == uint32_t(Format)) return true;
    if (S.Ready) ShutdownOverlay();
    if (!Window || Instance == VK_NULL_HANDLE || Device == VK_NULL_HANDLE) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& Io = ImGui::GetIO();
    Io.ConfigFlags |=
        ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_DockingEnable;
    Io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    if (!ImGui_ImplSDL3_InitForVulkan(Window)) {
        ImGui::DestroyContext();
        return false;
    }

    if (!Detail::LoadImGuiVulkanFunctions(Instance, Physical, Device)) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    ImGui_ImplVulkan_InitInfo Info{};
    Info.ApiVersion = VK_API_VERSION_1_3;
    Info.Instance = Instance;
    Info.PhysicalDevice = Physical;
    Info.Device = Device;
    Info.QueueFamily = QueueFamily;
    Info.Queue = Queue;
    Info.DescriptorPoolSize = 64u;
    Info.MinImageCount = 2u;
    Info.ImageCount = std::max<uint32_t>(ImageCount, 2u);
    Info.UseDynamicRendering = true;
    Info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1u;
    Info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &Format;
    Info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    Info.CheckVkResultFn = Detail::CheckVkResult;
    if (!ImGui_ImplVulkan_Init(&Info)) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        return false;
    }
    S.Format = uint32_t(Format);
    S.Ready = true;
    return true;
}

ImDrawData* BeginOverlayFrame(VkExtent2D Extent) {
    auto& S = Detail::GetOverlayState();
    if (!S.Ready) return nullptr;
    Detail::RecordFrameInterval(S);

    std::vector<SDL_Event> Queued;
    {
        std::lock_guard Lock(S.EventMutex);
        Queued.swap(S.Events);
    }
    for (const SDL_Event& Ev : Queued) ImGui_ImplSDL3_ProcessEvent(&Ev);

    const bool ShowMenu = IsMenuOpen();
    const bool ShowPerf = IsPerfOverlayVisible();
    const bool ShowSimple = IsSimpleOverlayVisible();
    const bool ShowStartup = S.StartupModalOpen.load(std::memory_order_relaxed);
    if (!ShowMenu && !ShowPerf && !ShowSimple && !ShowStartup && !S.QuitConfirmRequested.load()) return nullptr;

    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    // Keep the interface readable from 720p through 8K.
    ImGui::GetIO().FontGlobalScale = std::clamp(float(Extent.height) / 1080.0f, 1.0f, 4.0f);
    Detail::UpdateShaderActivity(S);

    if (ShowStartup)
        Detail::BuildStartupModalWindow(S);
    else if (ShowMenu && !S.QuitOpenedFromGameplay.load(std::memory_order_relaxed))
        Detail::BuildSettingsMenuWindow(S);
    Detail::BuildQuitConfirmationPopup(S);

    Gx2::SetPerfLive(ShowPerf);
    Gx2::SetSimplePerfLive(ShowSimple);
    if (ShowPerf) Detail::BuildPerformanceAndDebugWindows(S, Extent.width, Extent.height);
    if (ShowSimple) Detail::BuildSimpleFpsOverlay(S);

    ImGui::Render();
    return ImGui::GetDrawData();
}

bool RenderOverlayDrawData(ImDrawData* DrawData, VkCommandBuffer Cb, VkImage Target, VkImageView TargetView,
                           VkExtent2D Extent, VkImageLayout CurrentLayout) {
    if (!DrawData || DrawData->CmdListsCount == 0) return false;

    if (CurrentLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        VkImageMemoryBarrier Barrier{};
        Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        Barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        Barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        Barrier.oldLayout = CurrentLayout;
        Barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        Barrier.srcQueueFamilyIndex = Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        Barrier.image = Target;
        Barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
        vkCmdPipelineBarrier(Cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0u, 0u,
                             nullptr, 0u, nullptr, 1u, &Barrier);
    }

    VkRenderingAttachmentInfo Color{};
    Color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    Color.imageView = TargetView;
    Color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    Color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    Color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo Rendering{};
    Rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    Rendering.renderArea = {{0, 0}, Extent};
    Rendering.layerCount = 1u;
    Rendering.colorAttachmentCount = 1u;
    Rendering.pColorAttachments = &Color;
    vkCmdBeginRendering(Cb, &Rendering);
    ImGui_ImplVulkan_RenderDrawData(DrawData, Cb);
    vkCmdEndRendering(Cb);
    return true;
}

bool HasOverlayDrawData(const ImDrawData* DrawData) {
    return DrawData && DrawData->CmdListsCount > 0;
}

bool RenderOverlayDrawDataInActivePass(ImDrawData* DrawData, VkCommandBuffer Cb) {
    if (!DrawData || DrawData->CmdListsCount == 0) return false;
    ImGui_ImplVulkan_RenderDrawData(DrawData, Cb);
    return true;
}

void ShutdownOverlay() {
    auto& S = Detail::GetOverlayState();
    if (!S.Ready) return;
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    Detail::ClearImGuiMappedRanges();
    S.Ready = false;
    S.Format = 0u;
    S.FrameHistory.clear();
    S.MaxFps = 0.0f;
}

} // namespace SplatPortEngine::Renderer::Ui
