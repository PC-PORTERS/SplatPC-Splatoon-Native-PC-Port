#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"

#include <algorithm>
#include <cstdio>

namespace SplatPortEngine::Renderer::Ui::Detail {

static ImVec4 FpsColor(float Fps) {
    if (Fps >= 55.0f) return ImVec4(0.45f, 0.90f, 0.45f, 1.0f);
    if (Fps >= 40.0f) return ImVec4(0.95f, 0.85f, 0.35f, 1.0f);
    return ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
}

static const char* PresentModeName(VkPresentModeKHR Mode) {
    switch (Mode) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
    case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
    case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
    default: return "OTHER";
    }
}

void UpdateShaderActivity(OverlayState& S) {
    const uint64_t Compiles = Vulkan::GetShaderCompileCount();
    const uint64_t Hits = Vulkan::GetShaderDiskHits();
    const double Now = ImGui::GetTime();
    if (Compiles != S.ShaderCompiles || Hits != S.ShaderHits) {
        S.ShaderCompiles = Compiles;
        S.ShaderHits = Hits;
        S.ShaderLastChange = Now;
    }
    S.ShaderCompiling = (Now - S.ShaderLastChange) < 0.75;
}

void RecordFrameInterval(OverlayState& S) {
    const auto Now = std::chrono::steady_clock::now();
    if (S.HasLastPresent) {
        const float Ms = std::chrono::duration<float, std::milli>(Now - S.LastPresentTime).count();
        if (Ms > 0.0f && Ms < 2000.0f) {
            S.FrameHistory.push_back(Ms);
            if (S.FrameHistory.size() > 240u) S.FrameHistory.erase(S.FrameHistory.begin());
        }
    }
    S.LastPresentTime = Now;
    S.HasLastPresent = true;
}

static void ComputeFrameStats(const std::vector<float>& History, float& OutCurFps, float& OutAvgFps, float& OutP95Ms,
                              float& OutWorstMs) {
    if (History.empty()) {
        OutCurFps = OutAvgFps = OutP95Ms = OutWorstMs = 0.0f;
        return;
    }
    const float LastMs = History.back();
    OutCurFps = LastMs > 0.0f ? (1000.0f / LastMs) : 0.0f;
    float Sum = 0.0f;
    for (float V : History) Sum += V;
    const float AvgMs = Sum / static_cast<float>(History.size());
    OutAvgFps = AvgMs > 0.0f ? (1000.0f / AvgMs) : 0.0f;

    std::vector<float> Sorted = History;
    std::sort(Sorted.begin(), Sorted.end());
    OutP95Ms = Sorted[Sorted.size() * 95u / 100u];
    OutWorstMs = Sorted.back();
}

void BuildPerformanceAndDebugWindows(OverlayState& S, uint32_t Width, uint32_t Height) {
    float CurFps = 0.0f;
    float AvgFps = 0.0f;
    float P95Ms = 0.0f;
    float WorstMs = 0.0f;
    ComputeFrameStats(S.FrameHistory, CurFps, AvgFps, P95Ms, WorstMs);

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
    bool Open = true;
    if (ImGui::Begin("Performance", &Open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
        const float DisplayFps = AvgFps > 0.0f ? AvgFps : CurFps;
        ImGui::TextColored(FpsColor(DisplayFps), "%.0f FPS", DisplayFps);
        ImGui::SameLine();
        ImGui::TextDisabled("(F3 toggles)");
        ImGui::Separator();
        ImGui::Text("Frame  %.2f ms (avg)", DisplayFps > 0.0f ? 1000.0f / DisplayFps : 0.0f);
        ImGui::Text("P95    %.1f ms | Worst %.1f ms", P95Ms, WorstMs);
        ImGui::Text("Draws  %llu / frame", static_cast<unsigned long long>(Gx2::GpuDrawCount.load()));

        if (!S.FrameHistory.empty()) {
            const float GraphMax = std::max(33.3f, WorstMs);
            char Legend[64];
            std::snprintf(Legend, sizeof(Legend), "max %.1f ms", WorstMs);
            ImGui::PlotLines("##frame_ms", S.FrameHistory.data(), static_cast<int>(S.FrameHistory.size()), 0, Legend,
                             0.0f, GraphMax, ImVec2(280.0f, 64.0f));
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Render phases (last frame)");
        static const Gx2::PerfSlot Slots[] = {
            Gx2::PerfSlot::RenderBusy, Gx2::PerfSlot::Draw,    Gx2::PerfSlot::Vertex,    Gx2::PerfSlot::Index,
            Gx2::PerfSlot::Texture,    Gx2::PerfSlot::TexHash, Gx2::PerfSlot::ShaderKey, Gx2::PerfSlot::DisplayList,
            Gx2::PerfSlot::SubmitWait, Gx2::PerfSlot::Present, Gx2::PerfSlot::Pipeline,  Gx2::PerfSlot::Stage};
        for (const auto Slot : Slots) {
            const double Ms = double(Gx2::PerfLastNs[static_cast<size_t>(Slot)].load(std::memory_order_relaxed)) / 1e6;
            ImGui::Text("  %-12s %6.2f ms", Gx2::PerfSlotName(Slot), Ms);
        }

        if (ImGui::CollapsingHeader("Backend")) {
            const auto& Caps = Vulkan::GetCaps();
            ImGui::Text("Device %s", Caps.DeviceName.c_str());
            ImGui::Text("Vulkan %u.%u.%u, %s", VK_API_VERSION_MAJOR(Caps.ApiVersion),
                        VK_API_VERSION_MINOR(Caps.ApiVersion), VK_API_VERSION_PATCH(Caps.ApiVersion),
                        PresentModeName(Vulkan::GetPresentMode()));
            ImGui::Text("Presents %llu, swapchain %ux%u", static_cast<unsigned long long>(Vulkan::GetPresentCount()),
                        Width, Height);
            uint64_t DeviceLocal = 0u;
            uint64_t HostOnly = 0u;
            uint64_t HostVisLocal = 0u;
            Vulkan::GetMemoryUsageBreakdown(DeviceLocal, HostOnly, HostVisLocal);
            ImGui::Text("VRAM %.1f MB | Host %.1f MB | Images %llu", DeviceLocal / 1048576.0, HostOnly / 1048576.0,
                        static_cast<unsigned long long>(Vulkan::GetLiveImageCount()));
            const uint64_t Errors = Vulkan::GetValidationErrorCount();
            ImGui::Text("Validation errors %llu, warnings %llu", static_cast<unsigned long long>(Errors),
                        static_cast<unsigned long long>(Vulkan::GetValidationWarningCount()));
        }
    }
    ImGui::End();
    if (!Open) SetPerfOverlayVisible(false);

    ImGui::SetNextWindowPos(ImVec2(12.0f, 340.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
        if (S.ShaderCompiling)
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.35f, 1.0f), "Shaders compiling");
        else
            ImGui::TextDisabled("Shaders idle");
        ImGui::SameLine();
        ImGui::TextDisabled("(%llu compiled, %llu cache hits)", static_cast<unsigned long long>(S.ShaderCompiles),
                            static_cast<unsigned long long>(S.ShaderHits));
        ImGui::Text("Shader modules %llu", static_cast<unsigned long long>(Vulkan::GetShaderModuleCount()));
        bool Simple = IsSimpleOverlayVisible();
        if (ImGui::Checkbox("Simple FPS overlay", &Simple)) SetSimpleOverlayVisible(Simple);
    }
    ImGui::End();
}

void BuildSimpleFpsOverlay(OverlayState& S) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(Viewport->WorkPos.x + Viewport->WorkSize.x - 12.0f, Viewport->WorkPos.y + 12.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);
    constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##simple_fps", nullptr, Flags)) {
        float CurFps = 0.0f;
        float AvgFps = 0.0f;
        float P95 = 0.0f;
        float Worst = 0.0f;
        ComputeFrameStats(S.FrameHistory, CurFps, AvgFps, P95, Worst);
        const float Fps = CurFps > 0.0f ? CurFps : AvgFps;
        S.MaxFps = std::max(S.MaxFps, Fps);
        const float LastMs = S.FrameHistory.empty() ? 0.0f : S.FrameHistory.back();
        if (Fps > 0.0f)
            ImGui::TextColored(FpsColor(Fps), "%.0f FPS", Fps);
        else
            ImGui::TextDisabled("-- FPS");
        ImGui::Text("%.2f ms", LastMs);
        if (S.MaxFps > 0.0f) ImGui::Text("max %.0f FPS", S.MaxFps);
    }
    ImGui::End();
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
