#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Gx2/Perf.hpp"
#include "HostBridge.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"

#include <SDL3/SDL_video.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

bool LoadImGuiVulkanFunctions(VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device);
void ClearImGuiMappedRanges();

static void CheckVkResult(VkResult Res) {
    if (Res != VK_SUCCESS) Utils::TraceLog(Utils::LogLevel::Error, "imgui", "Vulkan error %d", static_cast<int>(Res));
}

struct ModTextureEntry {
    Vulkan::Image Img{};
    VkDescriptorSet Descriptor{VK_NULL_HANDLE};
};

static std::mutex& ModTextureMutex() {
    static std::mutex M;
    return M;
}

static std::unordered_map<uint64_t, ModTextureEntry>& ModTextures() {
    static std::unordered_map<uint64_t, ModTextureEntry> Map;
    return Map;
}

uint64_t CreateModRgbaTexture(const uint8_t* Rgba, uint32_t Width, uint32_t Height) {
    auto& S = GetOverlayState();
    if (!S.Ready || !Rgba || Width == 0u || Height == 0u || !Vulkan::IsDeviceReady()) return 0u;
    {
        std::lock_guard Lock(ModTextureMutex());
        if (ModTextures().size() >= 64u) return 0u;
    }

    const VkDeviceSize Bytes = VkDeviceSize(Width) * VkDeviceSize(Height) * 4u;
    Vulkan::ImageDesc Desc{};
    Desc.Type = VK_IMAGE_TYPE_2D;
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Depth = 1u;
    Desc.Levels = 1u;
    Desc.Layers = 1u;
    Desc.Usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    ModTextureEntry Entry{};
    if (!Vulkan::CreateImage(Entry.Img, Desc)) return 0u;

    const Vulkan::UploadSpan Span = Vulkan::AllocateUpload(Bytes, 16u);
    if (!Span.BufferHandle || !Span.Data) {
        Vulkan::DestroyImage(Entry.Img);
        return 0u;
    }
    std::memcpy(Span.Data, Rgba, static_cast<size_t>(Bytes));

    VkCommandBuffer Cb = Vulkan::GetCommandBuffer();
    VkBufferImageCopy Region{};
    Region.bufferOffset = Span.Offset;
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Region.imageExtent = {Width, Height, 1u};
    vkCmdCopyBufferToImage(Cb, Span.BufferHandle, Entry.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Region);
    Vulkan::NoteImageGpuWrite(Entry.Img);
    Vulkan::BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    Vulkan::ImageViewDesc VDesc{};
    VDesc.Type = VK_IMAGE_VIEW_TYPE_2D;
    VDesc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    VkImageView View = Vulkan::GetImageView(Entry.Img, VDesc);
    if (View == VK_NULL_HANDLE) {
        Vulkan::DestroyImage(Entry.Img);
        return 0u;
    }

    Entry.Descriptor = ImGui_ImplVulkan_AddTexture(View, VK_IMAGE_LAYOUT_GENERAL);
    if (Entry.Descriptor == VK_NULL_HANDLE) {
        Vulkan::DestroyImage(Entry.Img);
        return 0u;
    }

    const uint64_t Handle = reinterpret_cast<uint64_t>(Entry.Descriptor);
    std::lock_guard Lock(ModTextureMutex());
    ModTextures().emplace(Handle, std::move(Entry));
    return Handle;
}

void DestroyModTexture(uint64_t TexId) {
    if (!TexId) return;
    ModTextureEntry Entry{};
    {
        std::lock_guard Lock(ModTextureMutex());
        auto& Map = ModTextures();
        const auto It = Map.find(TexId);
        if (It == Map.end()) return;
        Entry = std::move(It->second);
        Map.erase(It);
    }
    VkDescriptorSet Ds = Entry.Descriptor;
    if (Entry.Img) Vulkan::DestroyImage(Entry.Img);
    if (Ds != VK_NULL_HANDLE) {
        Vulkan::DeferCleanup([Ds]() {
            if (GetOverlayState().Ready) ImGui_ImplVulkan_RemoveTexture(Ds);
        });
    }
}

void ClearModTextures() {
    std::unordered_map<uint64_t, ModTextureEntry> Map;
    {
        std::lock_guard Lock(ModTextureMutex());
        Map.swap(ModTextures());
    }
    for (auto& [Id, Entry] : Map) {
        (void)Id;
        if (Entry.Descriptor != VK_NULL_HANDLE && GetOverlayState().Ready) {
            ImGui_ImplVulkan_RemoveTexture(Entry.Descriptor);
        }
        if (Entry.Img) Vulkan::DestroyImage(Entry.Img);
    }
    ++GetOverlayState().TextureEpoch;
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
    Io.ConfigNavCursorVisibleAlways = true;
    Io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    Io.Fonts->AddFontDefault();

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
    Info.DescriptorPoolSize = 128u;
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
    S.SdlWindowId = SDL_GetWindowID(Window);
    S.Ready = true;
    return true;
}

static void DrainOverlayEvents(Detail::OverlayState& S) {
    std::vector<SDL_Event> Queued;
    {
        std::lock_guard Lock(S.EventMutex);
        Queued.swap(S.Events);
    }
    for (const SDL_Event& Ev : Queued) ImGui_ImplSDL3_ProcessEvent(&Ev);
}

static void DiscardOverlayEvents(Detail::OverlayState& S) {
    std::vector<SDL_Event> Dropped;
    {
        std::lock_guard Lock(S.EventMutex);
        Dropped.swap(S.Events);
    }
    for (const SDL_Event& Ev : Dropped) {
        if (!Detail::IsOverlayActionInputEvent(Ev.type)) ImGui_ImplSDL3_ProcessEvent(&Ev);
    }
}

static void ClearImGuiInputs(const Detail::OverlayState& S, bool RestoreMousePos) {
    ImGuiIO& Io = ImGui::GetIO();
    Io.ClearEventsQueue();
    Io.ClearInputKeys();
    Io.ClearInputMouse();
    if (RestoreMousePos && S.SdlWindowId != 0u) {
        SDL_Window* Win = SDL_GetWindowFromID(S.SdlWindowId);
        if (Win && SDL_GetMouseFocus() == Win && !SDL_GetWindowRelativeMouseMode(Win)) {
            float Mx = 0.0f;
            float My = 0.0f;
            SDL_GetMouseState(&Mx, &My);
            Io.AddMousePosEvent(Mx, My);
        }
    }
}

static void SyncOverlayMenuState(Detail::OverlayState& S, bool ShowMenu) {
    if (ShowMenu != S.PrevMenuOpen) {
        if (!ShowMenu) {
            Detail::ResetMenuSessionState(S);
        } else {
            S.PrevMenuOpen = true;
            S.DirectModPage = 0u;
            S.ModPageDirectOpen.store(false, std::memory_order_release);
            S.ModBackPressed.store(false, std::memory_order_release);
            S.FocusDirectCanvas = false;
            S.MenuAnim = 0.0f;
        }
    }
    if (!ShowMenu) {
        S.MenuAnim = 0.0f;
        return;
    }
    if (const SplatModHookHandle ReqPage = S.RequestedModPage.exchange(0u, std::memory_order_acq_rel); ReqPage != 0u) {
        S.DirectModPage = ReqPage;
        S.ModPageDirectOpen.store(true, std::memory_order_release);
        S.FocusDirectCanvas = true;
    }
}

struct OverlayVisibility {
    bool Menu{false};
    bool Perf{false};
    bool Simple{false};
    bool Startup{false};
    bool CompileToast{false};
};

static OverlayVisibility CollectOverlayVisibility(Detail::OverlayState& S) {
    OverlayVisibility Vis{};
    Vis.Menu = IsMenuOpen();
    Vis.Perf = IsPerfOverlayVisible();
    Vis.Simple = IsSimpleOverlayVisible();
    Vis.Startup = S.StartupModalOpen.load(std::memory_order_relaxed);
    Vis.CompileToast = !Vis.Startup && !Vis.Menu && Detail::ShouldShowCompileToast(S);
    return Vis;
}

static bool HasAnyActiveOverlay(const Detail::OverlayState& S, const OverlayVisibility& Vis) {
    return Vis.Menu || Vis.Perf || Vis.Simple || Vis.Startup || Vis.CompileToast || S.QuitConfirmRequested.load();
}

static bool IsInteractiveOverlay(const Detail::OverlayState& S, const OverlayVisibility& Vis) {
    return Vis.Menu || Vis.Perf || Vis.Startup || S.QuitConfirmRequested.load(std::memory_order_relaxed) ||
           S.QuitConfirmOpen.load(std::memory_order_relaxed);
}

static void SyncOverlayInputs(Detail::OverlayState& S, bool Interactive) {
    const bool ResetRequested = S.InputResetRequested.exchange(false, std::memory_order_acq_rel);
    if (!Interactive || !S.PrevInteractive || ResetRequested) {
        DiscardOverlayEvents(S);
        ClearImGuiInputs(S, Interactive);
    } else {
        DrainOverlayEvents(S);
    }
    S.PrevInteractive = Interactive;
}

static void RenderOverlayWindows(Detail::OverlayState& S, const OverlayVisibility& Vis, VkExtent2D Extent) {
    const float BaseScale = std::clamp(static_cast<float>(Extent.height) / 720.0f, 1.15f, 4.0f);
    const float UserScale = std::clamp(GetDisplayConfig().ImGuiScale.load(std::memory_order_relaxed), 0.5f, 3.0f);
    ImGui::GetIO().FontGlobalScale = BaseScale * UserScale;

    SyncOverlayMenuState(S, Vis.Menu);
    Detail::UpdateShaderActivity(S);

    if (Vis.Startup)
        Detail::BuildStartupModalWindow(S);
    else if (Vis.Menu && !S.QuitOpenedFromGameplay.load(std::memory_order_relaxed))
        Detail::BuildSettingsMenuWindow(S);
    Detail::BuildQuitConfirmationPopup(S);

    ImGui::GetIO().FontGlobalScale = 1.0f;
    if (Vis.Perf) Detail::BuildPerformanceAndDebugWindows(S, Extent.width, Extent.height);
    if (Vis.Simple) Detail::BuildSimpleFpsOverlay(S);
    if (Vis.CompileToast) Detail::BuildCompileToastOverlay(S, Vis.Perf);
}

ImDrawData* BeginOverlayFrame(VkExtent2D Extent) {
    auto& S = Detail::GetOverlayState();
    if (!S.Ready) return nullptr;
    Detail::RecordFrameInterval(S);

    const OverlayVisibility Vis = CollectOverlayVisibility(S);
    Gx2::SetPerfLive(Vis.Perf);
    Gx2::SetSimplePerfLive(Vis.Simple);
    const bool Active = HasAnyActiveOverlay(S, Vis);
    SyncOverlayInputs(S, Active && IsInteractiveOverlay(S, Vis));
    if (!Active) {
        if (S.PrevMenuOpen) {
            Detail::ResetMenuSessionState(S);
        } else {
            S.MenuAnim = 0.0f;
            S.ModPageDirectOpen.store(false, std::memory_order_release);
        }
        return nullptr;
    }

    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    RenderOverlayWindows(S, Vis, Extent);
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
    Gx2::SetPerfLive(false);
    Gx2::SetSimplePerfLive(false);
    Detail::ClearModTextures();
    Detail::ResetMenuSessionState(S);
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    Detail::ClearImGuiMappedRanges();
    S.Ready = false;
    S.PrevInteractive = false;
    S.InputResetRequested.store(false, std::memory_order_relaxed);
    S.Format = 0u;
    S.SdlWindowId = 0u;
    S.FrameHistory.clear();
    S.MaxFps = 0.0f;
    S.PendingCompiles = 0u;
    S.SkippedDraws = 0u;
    S.SkippedDrawsPerFrame = 0u;
    S.HasCompileActivity = false;
    S.NavHover.clear();
}

} // namespace SplatPortEngine::Renderer::Ui
