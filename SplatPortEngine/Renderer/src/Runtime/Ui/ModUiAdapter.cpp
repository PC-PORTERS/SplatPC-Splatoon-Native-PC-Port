#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Gx2/Detile.hpp"

#include <algorithm>
#include <cfloat>

namespace SplatPortEngine::Renderer::Ui::Detail {

static ImGuiCol MapModCol(int ColId) {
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

static ImGuiStyleVar MapModVar(int VarId) {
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

static ImU32 RgbaU32(float R, float G, float B, float A) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(R, G, B, A));
}

static uint64_t ModCreateRgbaTexture(void*, const uint8_t* Rgba, uint32_t W, uint32_t H) {
    return CreateModRgbaTexture(Rgba, W, H);
}

static void ModDestroyTexture(void*, uint64_t TexId) {
    DestroyModTexture(TexId);
}

static bool ModDetileGx2Mip0(void*, uint32_t WElem, uint32_t HElem, uint32_t PitchElem, uint32_t Bpe, uint32_t TileMode,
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

static void ModImageRounded(void*, uint64_t TexId, float W, float H, float Rounding, float BorderR, float BorderG,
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

static bool ModStageCard(void*, const char* Id, uint64_t TexId, const char* Title, const char* Badge, bool Selected,
                         float W, float H, float AccentR, float AccentG, float AccentB) {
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

static bool ModOptionCard(void*, const char* Id, const char* Title, const char* Subtitle, const char* Badge,
                          bool Selected, float W, float H, float AccentR, float AccentG, float AccentB) {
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

static const SplatModUiEx ModUiExInstance = {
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
    [](void*, const char* Label, int* CurrentItem, const char* const* Items, int ItemCount) {
        return (CurrentItem && Items && ItemCount > 0) ? ImGui::Combo(Label ? Label : "", CurrentItem, Items, ItemCount)
                                                       : false;
    },
};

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

} // namespace SplatPortEngine::Renderer::Ui::Detail
