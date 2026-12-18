#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <chrono>

namespace SplatPortEngine::Renderer::Ui::Detail {

bool ShouldShowCompileToast(const OverlayState& S) {
    if (Vulkan::GetPendingShaderCompileCount() > 0u) return true;
    if (!S.HasCompileActivity) return false;
    const auto Elapsed = std::chrono::steady_clock::now() - S.LastCompileActiveTime;
    return Elapsed < std::chrono::milliseconds(600);
}

void BuildCompileToastOverlay(const OverlayState& S, bool PerfOverlayVisible) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const ImVec2 Pos = PerfOverlayVisible
                           ? ImVec2(Viewport->WorkPos.x + 12.0f, Viewport->WorkPos.y + Viewport->WorkSize.y - 12.0f)
                           : ImVec2(Viewport->WorkPos.x + 12.0f, Viewport->WorkPos.y + 12.0f);
    const ImVec2 Pivot = PerfOverlayVisible ? ImVec2(0.0f, 1.0f) : ImVec2(0.0f, 0.0f);

    ImGui::SetNextWindowPos(Pos, ImGuiCond_Always, Pivot);
    ImGui::SetNextWindowBgAlpha(0.72f);
    constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##async_shader_toast", nullptr, Flags)) {
        if (S.PendingCompiles > 0u) {
            ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.30f, 1.0f), "Compiling shaders... (%llu)",
                               static_cast<unsigned long long>(S.PendingCompiles));
            if (S.SkippedDraws > 0u) {
                ImGui::TextDisabled("Skipped %llu draws (%llu/f)", static_cast<unsigned long long>(S.SkippedDraws),
                                    static_cast<unsigned long long>(S.SkippedDrawsPerFrame));
            }
        } else {
            ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.45f, 1.0f), "Shaders ready");
            if (S.SkippedDraws > 0u) {
                ImGui::TextDisabled("%llu draws skipped", static_cast<unsigned long long>(S.SkippedDraws));
            }
        }
    }
    ImGui::End();
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
