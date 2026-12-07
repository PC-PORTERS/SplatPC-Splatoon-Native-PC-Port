#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Gx2/Detile.hpp"
#include "HostBridge.hpp"
#include "Ui/DisplaySettings.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

namespace {

ImGuiCol MapModCol(int ColId) {
    switch (ColId) {
    case SPLATMOD_COL_TEXT: return ImGuiCol_Text;
    case SPLATMOD_COL_TEXT_DISABLED: return ImGuiCol_TextDisabled;
    case SPLATMOD_COL_WINDOW_BG: return ImGuiCol_WindowBg;
    case SPLATMOD_COL_CHILD_BG: return ImGuiCol_ChildBg;
    case SPLATMOD_COL_BORDER: return ImGuiCol_Border;
    case SPLATMOD_COL_FRAME_BG: return ImGuiCol_FrameBg;
    case SPLATMOD_COL_BUTTON: return ImGuiCol_Button;
    case SPLATMOD_COL_BUTTON_HOVERED: return ImGuiCol_ButtonHovered;
    case SPLATMOD_COL_BUTTON_ACTIVE: return ImGuiCol_ButtonActive;
    case SPLATMOD_COL_SCROLLBAR_BG: return ImGuiCol_ScrollbarBg;
    case SPLATMOD_COL_SCROLLBAR_GRAB: return ImGuiCol_ScrollbarGrab;
    case SPLATMOD_COL_SCROLLBAR_GRAB_HOVERED: return ImGuiCol_ScrollbarGrabHovered;
    default: return ImGuiCol_Text;
    }
}

ImGuiStyleVar MapModVar(int VarId) {
    switch (VarId) {
    case SPLATMOD_VAR_WINDOW_PADDING: return ImGuiStyleVar_WindowPadding;
    case SPLATMOD_VAR_WINDOW_ROUNDING: return ImGuiStyleVar_WindowRounding;
    case SPLATMOD_VAR_WINDOW_BORDER_SIZE: return ImGuiStyleVar_WindowBorderSize;
    case SPLATMOD_VAR_CHILD_ROUNDING: return ImGuiStyleVar_ChildRounding;
    case SPLATMOD_VAR_FRAME_PADDING: return ImGuiStyleVar_FramePadding;
    case SPLATMOD_VAR_FRAME_ROUNDING: return ImGuiStyleVar_FrameRounding;
    case SPLATMOD_VAR_FRAME_BORDER_SIZE: return ImGuiStyleVar_FrameBorderSize;
    case SPLATMOD_VAR_ITEM_SPACING: return ImGuiStyleVar_ItemSpacing;
    case SPLATMOD_VAR_SCROLLBAR_ROUNDING: return ImGuiStyleVar_ScrollbarRounding;
    default: return ImGuiStyleVar_FrameRounding;
    }
}

ImU32 RgbaU32(float R, float G, float B, float A) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(R, G, B, A));
}

uint64_t ModCreateRgbaTexture(void*, const uint8_t* Rgba, uint32_t W, uint32_t H) {
    return CreateModRgbaTexture(Rgba, W, H);
}

void ModDestroyTexture(void*, uint64_t TexId) {
    DestroyModTexture(TexId);
}

bool ModDetileGx2Mip0(void*, uint32_t WElem, uint32_t HElem, uint32_t PitchElem, uint32_t Bpe, uint32_t TileMode,
                      uint32_t Swizzle, const uint8_t* Tiled, size_t TiledSize, uint8_t* Out) {
    Gx2::DetileDesc Desc{};
    Desc.Width = WElem;
    Desc.Height = HElem;
    Desc.Pitch = PitchElem;
    Desc.BitsPerElement = Bpe;
    Desc.TileMode = TileMode;
    Desc.Swizzle = Swizzle;
    return Gx2::DetileMip0(Desc, Tiled, TiledSize, Out);
}

void ModImageRounded(void*, uint64_t TexId, float W, float H, float Rounding, float BorderR, float BorderG,
                     float BorderB, float BorderA) {
    const ImVec2 P0 = ImGui::GetCursorScreenPos();
    const ImVec2 P1(P0.x + W, P0.y + H);
    ImGui::Dummy(ImVec2(W, H));
    ImDrawList* Dl = ImGui::GetWindowDrawList();
    if (TexId != 0u) {
        Dl->AddImageRounded(static_cast<ImTextureID>(TexId), P0, P1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                            IM_COL32_WHITE, Rounding);
    } else {
        Dl->AddRectFilled(P0, P1, IM_COL32(34, 38, 56, 255), Rounding);
    }
    if (BorderA > 0.01f) {
        Dl->AddRect(P0, P1, RgbaU32(BorderR, BorderG, BorderB, BorderA), Rounding, 0, 2.0f);
    }
}

bool ModStageCard(void*, const char* Id, uint64_t TexId, const char* Title, const char* Badge, bool Selected, float W,
                  float H, float AccentR, float AccentG, float AccentB) {
    const ImVec2 P0 = ImGui::GetCursorScreenPos();
    const ImVec2 P1(P0.x + W, P0.y + H);
    const bool Clicked = ImGui::InvisibleButton(Id ? Id : "##card", ImVec2(W, H), ImGuiButtonFlags_EnableNav);
    const bool Hovered = ImGui::IsItemHovered();
    const bool Focused = ImGui::IsItemFocused();

    ImDrawList* Dl = ImGui::GetWindowDrawList();
    constexpr float Rounding = 10.0f;
    Dl->AddRectFilled(P0, P1, IM_COL32(22, 26, 40, 255), Rounding);

    if (TexId != 0u) {
        Dl->AddImageRounded(static_cast<ImTextureID>(TexId), P0, P1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                            IM_COL32_WHITE, Rounding);
    } else {
        Dl->AddRectFilledMultiColor(P0, P1, IM_COL32(36, 44, 68, 255), IM_COL32(48, 32, 68, 255),
                                    IM_COL32(24, 28, 44, 255), IM_COL32(20, 24, 38, 255));
    }

    const float ScrimTop = P0.y + H * 0.56f;
    Dl->AddRectFilledMultiColor(ImVec2(P0.x, ScrimTop), P1, IM_COL32(10, 12, 20, 20), IM_COL32(10, 12, 20, 20),
                                IM_COL32(8, 10, 16, 238), IM_COL32(8, 10, 16, 238));
    Dl->AddRectFilled(ImVec2(P0.x, P1.y - 30.0f), P1, IM_COL32(10, 12, 18, 225), Rounding,
                      ImDrawFlags_RoundCornersBottom);

    if (Hovered || Focused) {
        Dl->AddRectFilled(P0, P1, RgbaU32(AccentR, AccentG, AccentB, 0.14f), Rounding);
    }

    if (Title && *Title) {
        ImFont* Font = ImGui::GetFont();
        const float Size = ImGui::GetFontSize();
        const ImVec2 Tsz = Font->CalcTextSizeA(Size, FLT_MAX, W - 14.0f, Title);
        const float Tx = P0.x + std::max(7.0f, (W - Tsz.x) * 0.5f);
        const float Ty = P1.y - std::max(26.0f, Tsz.y + 6.0f);
        Dl->AddText(Font, Size, ImVec2(Tx + 1.5f, Ty + 1.5f), IM_COL32(0, 0, 0, 230), Title, nullptr, W - 14.0f);
        Dl->AddText(Font, Size, ImVec2(Tx, Ty), IM_COL32(255, 255, 255, 255), Title, nullptr, W - 14.0f);
    }

    if (Badge && *Badge) {
        const ImVec2 Bsz = ImGui::CalcTextSize(Badge);
        const ImVec2 Bp0(P0.x + 8.0f, P0.y + 8.0f);
        const ImVec2 Bp1(Bp0.x + Bsz.x + 14.0f, Bp0.y + Bsz.y + 6.0f);
        Dl->AddRectFilled(Bp0, Bp1, RgbaU32(AccentR, AccentG, AccentB, 0.95f), 6.0f);
        Dl->AddText(ImVec2(Bp0.x + 7.0f, Bp0.y + 3.0f), IM_COL32(12, 16, 24, 255), Badge);
    }

    if (Selected) {
        Dl->AddRect(P0, P1, RgbaU32(AccentR, AccentG, AccentB, 1.0f), Rounding, 0, 3.5f);
    } else {
        Dl->AddRect(P0, P1, IM_COL32(255, 255, 255, 42), Rounding, 0, 1.2f);
    }
    if (Focused || Hovered) {
        Dl->AddRect(ImVec2(P0.x - 2.0f, P0.y - 2.0f), ImVec2(P1.x + 2.0f, P1.y + 2.0f), IM_COL32(255, 255, 255, 245),
                    Rounding + 2.0f, 0, 2.8f);
    }
    return Clicked;
}

bool ModOptionCard(void*, const char* Id, const char* Title, const char* Subtitle, const char* Badge, bool Selected,
                   float W, float H, float AccentR, float AccentG, float AccentB) {
    const ImVec2 P0 = ImGui::GetCursorScreenPos();
    const ImVec2 P1(P0.x + W, P0.y + H);
    const bool Clicked = ImGui::InvisibleButton(Id ? Id : "##opt", ImVec2(W, H), ImGuiButtonFlags_EnableNav);
    const bool Hovered = ImGui::IsItemHovered();
    const bool Focused = ImGui::IsItemFocused();

    ImDrawList* Dl = ImGui::GetWindowDrawList();
    constexpr float Rounding = 11.0f;

    ImU32 Bg = IM_COL32(28, 32, 48, 240);
    if (Selected) {
        Bg = IM_COL32(int(24 + AccentR * 34), int(28 + AccentG * 34), int(42 + AccentB * 34), 245);
    } else if (Hovered || Focused) {
        Bg = IM_COL32(40, 46, 68, 250);
    }
    Dl->AddRectFilled(P0, P1, Bg, Rounding);
    Dl->AddRectFilled(P0, ImVec2(P0.x + 8.0f, P1.y), RgbaU32(AccentR, AccentG, AccentB, 0.95f), Rounding,
                      ImDrawFlags_RoundCornersLeft);

    const float TextLeft = P0.x + 20.0f;
    float WrapW = W - 34.0f;
    if (Badge && *Badge) {
        const ImVec2 Bsz = ImGui::CalcTextSize(Badge);
        const float Bw = Bsz.x + 18.0f;
        const ImVec2 Bp1(P1.x - 14.0f, P0.y + 14.0f + Bsz.y + 8.0f);
        const ImVec2 Bp0(Bp1.x - Bw, P0.y + 14.0f);
        Dl->AddRectFilled(Bp0, Bp1, RgbaU32(AccentR, AccentG, AccentB, 0.95f), 7.0f);
        Dl->AddText(ImVec2(Bp0.x + 9.0f, Bp0.y + 4.0f), IM_COL32(12, 16, 24, 255), Badge);
        WrapW = std::max(120.0f, Bp0.x - TextLeft - 10.0f);
    }

    if (Title && *Title) {
        ImFont* Font = ImGui::GetFont();
        const float Size = ImGui::GetFontSize() * 1.12f;
        Dl->AddText(Font, Size, ImVec2(TextLeft + 1.0f, P0.y + 11.0f), IM_COL32(0, 0, 0, 180), Title);
        Dl->AddText(Font, Size, ImVec2(TextLeft, P0.y + 10.0f), IM_COL32(255, 255, 255, 255), Title);
    }
    if (Subtitle && *Subtitle) {
        Dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.88f, ImVec2(TextLeft, P0.y + 38.0f),
                    IM_COL32(192, 204, 226, 245), Subtitle, nullptr, WrapW);
    }

    if (Selected) {
        Dl->AddRect(P0, P1, RgbaU32(AccentR, AccentG, AccentB, 1.0f), Rounding, 0, 3.0f);
    } else {
        Dl->AddRect(P0, P1, IM_COL32(255, 255, 255, 45), Rounding, 0, 1.2f);
    }
    if (Focused || Hovered) {
        Dl->AddRect(ImVec2(P0.x - 2.0f, P0.y - 2.0f), ImVec2(P1.x + 2.0f, P1.y + 2.0f), IM_COL32(255, 255, 255, 245),
                    Rounding + 2.0f, 0, 2.8f);
    }
    return Clicked;
}

const SplatModUiEx ModUiExInstance = {
    sizeof(SplatModUiEx),
    [](void*) { return GetOverlayState().TextureEpoch; },
    &ModCreateRgbaTexture,
    &ModDestroyTexture,
    &ModDetileGx2Mip0,
    [](void*, float* OutW, float* OutH) {
        const ImGuiViewport* Vp = ImGui::GetMainViewport();
        if (OutW) *OutW = Vp ? Vp->WorkSize.x : 1280.0f;
        if (OutH) *OutH = Vp ? Vp->WorkSize.y : 720.0f;
    },
    [](void*, float* OutW, float* OutH) {
        const ImVec2 Av = ImGui::GetContentRegionAvail();
        if (OutW) *OutW = Av.x;
        if (OutH) *OutH = Av.y;
    },
    [](void*) { return ImGui::GetTime(); },
    [](void*) { return GetOverlayState().ModBackPressed.exchange(false, std::memory_order_acq_rel); },
    [](void*, float Scale) { ImGui::SetWindowFontScale(Scale); },
    [](void*, int ColId, float R, float G, float B, float A) {
        ImGui::PushStyleColor(MapModCol(ColId), ImVec4(R, G, B, A));
    },
    [](void*, int Count) { ImGui::PopStyleColor(Count); },
    [](void*, int VarId, float Val) { ImGui::PushStyleVar(MapModVar(VarId), Val); },
    [](void*, int VarId, float X, float Y) { ImGui::PushStyleVar(MapModVar(VarId), ImVec2(X, Y)); },
    [](void*, int Count) { ImGui::PopStyleVar(Count); },
    [](void*, const char* Id, float W, float H, bool Border) {
        return ImGui::BeginChild(Id ? Id : "##child", ImVec2(W, H), Border ? ImGuiChildFlags_Borders : 0);
    },
    [](void*) { ImGui::EndChild(); },
    [](void*, float OffsetX, float Spacing) { ImGui::SameLine(OffsetX, Spacing); },
    [](void*, float W, float H) { ImGui::Dummy(ImVec2(W, H)); },
    [](void*, float X) { ImGui::SetCursorPosX(X); },
    [](void*, float Y) { ImGui::SetCursorPosY(Y); },
    [](void*) { return ImGui::GetCursorPosX(); },
    [](void*) { return ImGui::GetCursorPosY(); },
    [](void*) {
        ImGui::SetWindowFocus();
        ImGui::SetKeyboardFocusHere();
    },
    [](void*, const char* Label, float W, float H) { return ImGui::Button(Label ? Label : "", ImVec2(W, H)); },
    &ModImageRounded,
    [](void*, float X, float Y, float W, float H, float R, float G, float B, float A, float Rounding) {
        const ImVec2 Wp = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(Wp.x + X, Wp.y + Y), ImVec2(Wp.x + X + W, Wp.y + Y + H),
                                                  RgbaU32(R, G, B, A), Rounding);
    },
    &ModStageCard,
    &ModOptionCard,
    [](void*, float Width, float R, float G, float B, float A, const char* Text) {
        if (!Text) return;
        const ImVec2 Tsz = ImGui::CalcTextSize(Text);
        const float Cx = ImGui::GetCursorPosX();
        if (Width > Tsz.x) ImGui::SetCursorPosX(Cx + (Width - Tsz.x) * 0.5f);
        ImGui::TextColored(ImVec4(R, G, B, A), "%s", Text);
    },
};

bool DrawNavItem(OverlayState& S, const char* Id, const char* Label, bool Active, float Width,
                 const char* Badge = nullptr) {
    const float H = ImGui::GetFrameHeight() + 4.0f;
    const ImVec2 P0 = ImGui::GetCursorScreenPos();
    const ImVec2 P1(P0.x + Width, P0.y + H);
    const bool Clicked = ImGui::InvisibleButton(Id, ImVec2(Width, H), ImGuiButtonFlags_EnableNav);
    const bool Hovered = ImGui::IsItemHovered();
    const bool Focused = ImGui::IsItemFocused();

    const ImGuiID Key = ImGui::GetID(Id);
    const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    float& Ht = S.NavHover[Key];
    const float Goal = (Active || Hovered || Focused) ? 1.0f : 0.0f;
    Ht += (Goal - Ht) * std::min(1.0f, Dt * 14.0f);

    const ImVec4 BtnCol = ImGui::GetStyleColorVec4(ImGuiCol_Button);
    const ImVec4 AccentCol = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
    const ImVec4 TextCol = ImGui::GetStyleColorVec4(ImGuiCol_Text);

    ImDrawList* Dl = ImGui::GetWindowDrawList();
    if (Active || Ht > 0.02f) {
        const float BgAlpha = Active ? 0.55f : 0.35f * Ht;
        Dl->AddRectFilled(P0, P1, ImGui::GetColorU32(ImVec4(BtnCol.x, BtnCol.y, BtnCol.z, BgAlpha)), 3.0f);
    }
    if (Active || Ht > 0.05f) {
        const float BarH = H * (Active ? 0.62f : 0.42f * Ht);
        const float By0 = P0.y + (H - BarH) * 0.5f;
        const float BarAlpha = Active ? 1.0f : 0.78f * Ht;
        Dl->AddRectFilled(ImVec2(P0.x + 2.0f, By0), ImVec2(P0.x + 5.0f, By0 + BarH),
                          ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, BarAlpha)), 1.5f);
    }
    if (Focused) {
        Dl->AddRect(P0, P1, ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, 0.90f)), 3.0f, 0, 1.5f);
    }

    const ImVec2 Tsz = ImGui::CalcTextSize(Label);
    const float Ty = P0.y + (H - Tsz.y) * 0.5f;
    const float TextAlpha = (Active || Hovered) ? 1.0f : 0.80f;
    Dl->AddText(ImVec2(P0.x + 12.0f, Ty), ImGui::GetColorU32(ImVec4(TextCol.x, TextCol.y, TextCol.z, TextAlpha)),
                Label);

    if (Badge && *Badge) {
        const ImVec2 Bsz = ImGui::CalcTextSize(Badge);
        const float Bx = P1.x - Bsz.x - 8.0f;
        if (Bx > P0.x + 18.0f + Tsz.x) {
            Dl->AddText(ImVec2(Bx, Ty), ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, 0.90f)),
                        Badge);
        }
    }
    return Clicked;
}

void DrawDisplayPage(OverlayState& S) {
    auto& Cfg = GetDisplayConfig();
    ImGui::SeparatorText("Window");
    bool Fullscreen = S.FullscreenMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Fullscreen", &Fullscreen)) {
        S.FullscreenValue.store(Fullscreen, std::memory_order_relaxed);
        S.FullscreenRequested.store(true, std::memory_order_relaxed);
        Cfg.Fullscreen.store(Fullscreen, std::memory_order_relaxed);
    }
    bool Borderless = S.BorderlessMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Borderless window", &Borderless)) {
        S.BorderlessValue.store(Borderless, std::memory_order_relaxed);
        S.BorderlessRequested.store(true, std::memory_order_relaxed);
        Cfg.Borderless.store(Borderless, std::memory_order_relaxed);
    }
    bool ForceNativeAspect = Cfg.ForceNativeAspect.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Lock 16:9 aspect ratio", &ForceNativeAspect)) {
        Cfg.ForceNativeAspect.store(ForceNativeAspect, std::memory_order_relaxed);
    }

    ImGui::SeparatorText("Frame Rate & Quality");
    bool Gsync = Cfg.Gsync.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("VRR / Immediate Present (G-Sync / FreeSync)", &Gsync)) Cfg.Gsync.store(Gsync);
    bool Fps120 = Cfg.Fps120.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("120 FPS Interpolation", &Fps120)) {
        Cfg.Fps120.store(Fps120, std::memory_order_relaxed);
        if (!Fps120) Cfg.Fps180.store(false, std::memory_order_relaxed);
    }
    bool Fps180 = Cfg.Fps180.load(std::memory_order_relaxed);
    if (Fps120 && ImGui::Checkbox("180 FPS Interpolation (Experimental)", &Fps180)) {
        Cfg.Fps180.store(Fps180, std::memory_order_relaxed);
    }
    int Aniso = Cfg.MaxAnisotropy.load(std::memory_order_relaxed);
    if (ImGui::SliderInt("Anisotropic Filtering", &Aniso, 1, 16, "%dx")) {
        Cfg.MaxAnisotropy.store(Aniso, std::memory_order_relaxed);
    }

    ImGui::SeparatorText("FPS Overlays");
    bool PerfVis = IsPerfOverlayVisible();
    if (ImGui::Checkbox("Performance overlay (F3)", &PerfVis)) SetPerfOverlayVisible(PerfVis);
    bool SimpleVis = IsSimpleOverlayVisible();
    if (ImGui::Checkbox("Simple FPS overlay", &SimpleVis)) SetSimpleOverlayVisible(SimpleVis);
}

void DrawModCustomPage(OverlayState& S, const std::vector<ExtensionPage>& ModPages) {
    const ExtensionPage* Active = nullptr;
    for (const auto& P : ModPages) {
        if (P.Handle == S.ActiveModPage) {
            Active = &P;
            break;
        }
    }
    if (!Active || !Active->Draw) {
        S.ActiveModPage = 0u;
        S.ModPageDirect = false;
        S.ModPageDirectOpen.store(false, std::memory_order_release);
        S.ShowModsView = true;
        return;
    }

    const int Result = Active->Draw(&GetModUiAdapter(), Active->User);
    if (Result == SPLATMOD_MENU_QUIT) {
        OpenQuitConfirmation();
    } else if (Result == SPLATMOD_MENU_CLOSE) {
        S.ActiveModPage = 0u;
        S.ModPageDirect = false;
        S.ModPageDirectOpen.store(false, std::memory_order_release);
        S.ModBackPressed.store(false, std::memory_order_release);
        SetMenuOpen(false);
        return;
    } else if (Result == SPLATMOD_MENU_BACK) {
        S.ActiveModPage = 0u;
        const bool Direct = S.ModPageDirect;
        S.ModPageDirect = false;
        S.ModPageDirectOpen.store(false, std::memory_order_release);
        S.ModBackPressed.store(false, std::memory_order_release);
        if (Direct) {
            SetMenuOpen(false);
        } else {
            S.ShowModsView = true;
        }
        return;
    }

    if (!S.ModPageDirect) {
        ImGui::Separator();
        if (ImGui::Button("Back", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
            S.ActiveModPage = 0u;
            S.ModPageDirect = false;
            S.ModPageDirectOpen.store(false, std::memory_order_release);
            S.ShowModsView = true;
        }
    }
}

void DrawModsPage(OverlayState& S, const std::vector<ExtensionPage>& ModPages) {
    const auto& Host = GetHostCallbacks();
    std::vector<HostModEntry> LoadedMods;
    if (Host.ListMods) Host.ListMods(LoadedMods, Host.User);

    size_t EnabledCount = 0u;
    for (const auto& M : LoadedMods) {
        if (M.Enabled) ++EnabledCount;
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Mods (%zu/%zu enabled)", EnabledCount, LoadedMods.size());
    if (Host.RescanMods) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Rescan")) {
            S.ModToggleError.clear();
            S.ConfirmDeleteModId.clear();
            Host.RescanMods(Host.User);
            if (Host.ListMods) Host.ListMods(LoadedMods, Host.User);
        }
    }
    ImGui::Separator();

    if (LoadedMods.empty()) {
        ImGui::TextDisabled("No mods installed in mods/.");
    } else if (ImGui::BeginTable("##mods_table", 2,
                                 ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg |
                                     ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("mod", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("actions", ImGuiTableColumnFlags_WidthFixed);

        for (const auto& Mod : LoadedMods) {
            ImGui::TableNextRow();
            ImGui::PushID(Mod.Id.c_str());

            ImGui::TableSetColumnIndex(0);
            bool Enabled = Mod.Enabled;
            ImGui::BeginDisabled(!Host.SetModEnabled);
            if (ImGui::Checkbox("##enabled", &Enabled) && Host.SetModEnabled) {
                S.ModToggleError.clear();
                S.ConfirmDeleteModId.clear();
                std::string Err;
                if (!Host.SetModEnabled(Mod.Id.c_str(), Enabled, &Err, Host.User)) {
                    S.ModToggleError = Err.empty() ? (Mod.Name + ": toggle failed") : (Mod.Name + ": " + Err);
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginGroup();
            if (Mod.Enabled) {
                ImGui::TextWrapped("%s %s", Mod.Name.c_str(), Mod.Version.c_str());
            } else {
                ImGui::TextDisabled("%s %s (Disabled)", Mod.Name.c_str(), Mod.Version.c_str());
            }
            if (!Mod.Author.empty()) {
                ImGui::TextDisabled("by %s", Mod.Author.c_str());
            }
            ImGui::EndGroup();

            ImGui::TableSetColumnIndex(1);
            if (Host.DeleteMod) {
                if (S.ConfirmDeleteModId == Mod.Id) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.16f, 0.16f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.22f, 0.22f, 1.0f));
                    if (ImGui::SmallButton("Confirm Delete")) {
                        S.ModToggleError.clear();
                        std::string Err;
                        if (!Host.DeleteMod(Mod.Id.c_str(), &Err, Host.User)) {
                            S.ModToggleError = Err.empty() ? (Mod.Name + ": delete failed") : (Mod.Name + ": " + Err);
                        }
                        S.ConfirmDeleteModId.clear();
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Cancel")) S.ConfirmDeleteModId.clear();
                } else if (ImGui::SmallButton("Delete")) {
                    S.ConfirmDeleteModId = Mod.Id;
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (!S.ModToggleError.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", S.ModToggleError.c_str());
    }

    if (!ModPages.empty()) {
        ImGui::Spacing();
        ImGui::SeparatorText("Mod Menus");
        for (const auto& P : ModPages) {
            if (ImGui::Button(P.Title.c_str())) {
                S.ActiveModPage = P.Handle;
                S.ModPageDirect = false;
                S.ModPageDirectOpen.store(false, std::memory_order_release);
            }
            if (P.Status) {
                if (const char* St = P.Status(P.User); St && *St) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", St);
                }
            }
        }
    }
}

} // namespace

ScopedPauseStyle::ScopedPauseStyle() {
    const float S = std::max(1.0f, ImGui::GetIO().FontGlobalScale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * S, 12.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * S, 5.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * S, 4.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * S, 6.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(6.0f * S, 4.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 2.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 3.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 12.0f * S);
}

ScopedPauseStyle::~ScopedPauseStyle() {
    ImGui::PopStyleVar(16);
}

const SplatModUi& GetModUiAdapter() {
    static const SplatModUi Adapter = {
        nullptr,
        [](void*, const char* Text) { ImGui::TextUnformatted(Text ? Text : ""); },
        [](void*, float R, float G, float B, float A, const char* Text) {
            ImGui::TextColored(ImVec4(R, G, B, A), "%s", Text ? Text : "");
        },
        [](void*, const char* Text) { ImGui::TextWrapped("%s", Text ? Text : ""); },
        [](void*) { ImGui::Separator(); },
        [](void*, const char* Label) { ImGui::SeparatorText(Label ? Label : ""); },
        [](void*) { ImGui::Spacing(); },
        [](void*) { ImGui::SameLine(); },
        [](void*, const char* Label, float Width) { return ImGui::Button(Label ? Label : "", ImVec2(Width, 0.0f)); },
        [](void*, const char* Label, bool* Val) { return Val ? ImGui::Checkbox(Label ? Label : "", Val) : false; },
        [](void*, const char* Label, int* Val, int MinV, int MaxV, const char* Fmt) {
            return Val ? ImGui::SliderInt(Label ? Label : "", Val, MinV, MaxV, (Fmt && *Fmt) ? Fmt : "%d") : false;
        },
        [](void*, const char* Label, const char* Hint, char* Buf, size_t Cap) {
            return (Buf && Cap > 0u) ? ImGui::InputTextWithHint(Label ? Label : "", Hint ? Hint : "", Buf, Cap) : false;
        },
        [](void*, bool Disabled) { ImGui::BeginDisabled(Disabled); },
        [](void*) { ImGui::EndDisabled(); },
        [](void*, const char* Text) { ImGui::SetClipboardText(Text ? Text : ""); },
        &ModUiExInstance,
    };
    return Adapter;
}

void BuildSettingsMenuWindow(OverlayState& S) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const ImVec2 Center(Viewport->WorkPos.x + Viewport->WorkSize.x * 0.5f,
                        Viewport->WorkPos.y + Viewport->WorkSize.y * 0.5f);

    std::vector<ExtensionPage> Tabs, Mods;
    std::string ReqTab, TogTab, GameTitle;
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        Tabs = S.SettingsTabs;
        Mods = S.ModPages;
        ReqTab.swap(S.RequestedTabTitle);
        TogTab.swap(S.ToggledTabTitle);
        GameTitle = S.GameDisplayTitle;
    }

    if (!ReqTab.empty()) {
        for (size_t I = 0u; I < Tabs.size(); ++I) {
            if (Tabs[I].Title == ReqTab) {
                S.ActiveTab = static_cast<int>(I) + 1;
                S.ShowModsView = false;
                S.ActiveModPage = 0u;
                S.ModPageDirect = false;
                S.ModPageDirectOpen.store(false, std::memory_order_release);
                break;
            }
        }
    }
    if (!TogTab.empty()) {
        for (size_t I = 0u; I < Tabs.size(); ++I) {
            if (Tabs[I].Title == TogTab) {
                if (S.ActiveTab == static_cast<int>(I) + 1 && !S.ShowModsView)
                    SetMenuOpen(false);
                else {
                    S.ActiveTab = static_cast<int>(I) + 1;
                    S.ShowModsView = false;
                    S.ActiveModPage = 0u;
                    S.ModPageDirect = false;
                    S.ModPageDirectOpen.store(false, std::memory_order_release);
                }
                break;
            }
        }
    }

    if (S.ActiveModPage != 0u) {
        const bool StillExists =
            std::any_of(Mods.begin(), Mods.end(), [&](const ExtensionPage& P) { return P.Handle == S.ActiveModPage; });
        if (!StillExists) {
            S.ActiveModPage = 0u;
            S.ModPageDirect = false;
            S.ModPageDirectOpen.store(false, std::memory_order_release);
        }
    }

    if (S.ActiveModPage != 0u && S.ModPageDirect) {
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            Viewport->Pos, ImVec2(Viewport->Pos.x + Viewport->Size.x, Viewport->Pos.y + Viewport->Size.y),
            IM_COL32(6, 8, 16, 185));
        const ImVec2 WinSz(std::min(Viewport->WorkSize.x * 0.90f, 1120.0f),
                           std::min(Viewport->WorkSize.y * 0.88f, 700.0f));
        ImGui::SetNextWindowPos(Center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(WinSz, ImGuiCond_Always);
        if (S.FocusDirectCanvas) {
            ImGui::SetNextWindowFocus();
            S.FocusDirectCanvas = false;
        }
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.13f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.66f, 0.94f, 0.12f, 0.90f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 20.0f));
        if (ImGui::Begin("##mod_direct_canvas", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
            DrawModCustomPage(S, Mods);
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
        return;
    }

    S.ModPageDirectOpen.store(false, std::memory_order_release);
    if (!S.ShowModsView && S.ActiveTab < 0) S.ActiveTab = 0;

    const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    S.MenuAnim = std::min(1.0f, S.MenuAnim + Dt * 12.0f);
    const float Ease = 1.0f - (1.0f - S.MenuAnim) * (1.0f - S.MenuAnim);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        Viewport->Pos, ImVec2(Viewport->Pos.x + Viewport->Size.x, Viewport->Pos.y + Viewport->Size.y),
        IM_COL32(0, 0, 0, int(135.0f * Ease)));

    ScopedPauseStyle PauseStyle;

    const float UiScale = std::max(1.0f, ImGui::GetIO().FontGlobalScale);
    const float WinW =
        std::clamp(Viewport->WorkSize.x * 0.74f, std::min(680.0f * UiScale, Viewport->WorkSize.x - 20.0f),
                   std::min(1040.0f * UiScale, Viewport->WorkSize.x - 20.0f));
    const float WinH =
        std::clamp(Viewport->WorkSize.y * 0.78f, std::min(460.0f * UiScale, Viewport->WorkSize.y - 20.0f),
                   std::min(680.0f * UiScale, Viewport->WorkSize.y - 20.0f));
    ImGui::SetNextWindowPos(Center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(WinW, WinH), ImGuiCond_Always);

    bool Open = true;
    constexpr ImGuiWindowFlags WinFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
                                          ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("###settings", &Open, WinFlags)) {
        ImGui::End();
        return;
    }

    const float AvailW = ImGui::GetContentRegionAvail().x;
    const float RailW = std::clamp(AvailW * 0.24f, 140.0f * UiScale, 210.0f * UiScale);

    if (ImGui::BeginChild("##pause_nav", ImVec2(RailW, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", GameTitle.c_str());
        ImGui::Separator();
        ImGui::Spacing();

        const float BottomH = (ImGui::GetFrameHeight() + 4.0f) * 2.0f + ImGui::GetStyle().ItemSpacing.y * 3.0f;
        if (ImGui::BeginChild("##nav_scroll", ImVec2(0.0f, -BottomH), 0)) {
            const float BtnW = ImGui::GetContentRegionAvail().x;
            if (DrawNavItem(S, "##nav_display", "Display", !S.ShowModsView && S.ActiveTab == 0, BtnW)) {
                S.ShowModsView = false;
                S.ActiveTab = 0;
                S.ActiveModPage = 0u;
                S.ModToggleError.clear();
                S.ConfirmDeleteModId.clear();
            }
            for (size_t I = 0u; I < Tabs.size(); ++I) {
                char IdBuf[32]{};
                std::snprintf(IdBuf, sizeof(IdBuf), "##nav_tab_%zu", I);
                const char* Badge = (Tabs[I].Status) ? Tabs[I].Status(Tabs[I].User) : nullptr;
                const bool Active = !S.ShowModsView && S.ActiveTab == static_cast<int>(I) + 1;
                if (DrawNavItem(S, IdBuf, Tabs[I].Title.c_str(), Active, BtnW, Badge)) {
                    S.ShowModsView = false;
                    S.ActiveTab = static_cast<int>(I) + 1;
                    S.ActiveModPage = 0u;
                    S.ModToggleError.clear();
                    S.ConfirmDeleteModId.clear();
                }
            }
            if (DrawNavItem(S, "##nav_mods", "Mods", S.ShowModsView, BtnW)) {
                S.ShowModsView = true;
                S.ActiveTab = -1;
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        const float BtnW = ImGui::GetContentRegionAvail().x;
        if (ImGui::Button("Resume", ImVec2(BtnW, 0.0f))) SetMenuOpen(false);
        if (ImGui::Button("Quit Game", ImVec2(BtnW, 0.0f))) OpenQuitConfirmation();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    if (ImGui::BeginChild("##pause_content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        const char* HeaderTitle = "Display";
        if (S.ShowModsView) {
            HeaderTitle = "Mods";
            if (S.ActiveModPage != 0u) {
                for (const auto& P : Mods) {
                    if (P.Handle == S.ActiveModPage) {
                        HeaderTitle = P.Title.c_str();
                        break;
                    }
                }
            }
        } else if (S.ActiveTab > 0 && static_cast<size_t>(S.ActiveTab - 1) < Tabs.size()) {
            HeaderTitle = Tabs[static_cast<size_t>(S.ActiveTab - 1)].Title.c_str();
        }
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", HeaderTitle);
        ImGui::Separator();
        ImGui::Spacing();

        if (S.ShowModsView && S.ActiveModPage != 0u) {
            DrawModCustomPage(S, Mods);
        } else if (S.ShowModsView) {
            DrawModsPage(S, Mods);
        } else if (S.ActiveTab > 0 && static_cast<size_t>(S.ActiveTab - 1) < Tabs.size()) {
            const auto& Tab = Tabs[static_cast<size_t>(S.ActiveTab - 1)];
            if (Tab.Draw) {
                const int Result = Tab.Draw(&GetModUiAdapter(), Tab.User);
                if (Result == SPLATMOD_MENU_QUIT)
                    OpenQuitConfirmation();
                else if (Result == SPLATMOD_MENU_CLOSE)
                    SetMenuOpen(false);
                else if (Result == SPLATMOD_MENU_BACK)
                    S.ActiveTab = 0;
            }
        } else {
            DrawDisplayPage(S);
        }
    }
    ImGui::EndChild();

    ImGui::End();
    if (S.ActiveTab != S.PrevActiveTab) {
        SetInputCaptureActive(false);
        S.PrevActiveTab = S.ActiveTab;
    }
    if (!Open) SetMenuOpen(false);
}

} // namespace Detail

} // namespace SplatPortEngine::Renderer::Ui
