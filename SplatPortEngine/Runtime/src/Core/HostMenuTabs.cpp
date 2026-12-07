#include "Cafe/NnNfp.hpp"
#include "Core/KeybindMenu.hpp"
#include "Core/Settings.hpp"
#include "Online/OnlineBoot.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <cstring>
#include <string>

namespace SplatPortEngine::Runtime {

namespace Detail {

int DrawFriendsTab(const SplatModUi* Ui, void*);
const char* FriendsTabStatus(void*);
int DrawAmiiboTab(const SplatModUi* Ui, void*);

static void CopyField(char* Dst, size_t Cap, const std::string& Src) {
    if (!Cap) return;
    const size_t N = std::min(Src.size(), Cap - 1u);
    std::memcpy(Dst, Src.data(), N);
    Dst[N] = '\0';
}

struct LoginFormState {
    bool Loaded{false};
    bool Submitted{false};
    char Pseudo[16]{};
    char Server[64]{};
    char RegisterUrl[256]{};
    char Nncs1[32]{};
    char Nncs2[32]{};
};

static LoginFormState& GetLoginForm() {
    static LoginFormState State;
    if (!State.Loaded) {
        const auto Form = Online::CurrentLoginForm();
        CopyField(State.Pseudo, sizeof(State.Pseudo), Form.Pseudo);
        CopyField(State.Server, sizeof(State.Server), Form.Server);
        CopyField(State.RegisterUrl, sizeof(State.RegisterUrl), Form.RegisterUrl);
        CopyField(State.Nncs1, sizeof(State.Nncs1), Form.Nncs1);
        CopyField(State.Nncs2, sizeof(State.Nncs2), Form.Nncs2);
        State.Loaded = true;
    }
    return State;
}

static int DrawOnlineLoginUi(const SplatModUi* Ui, bool StartupMode) {
    auto& F = GetLoginForm();
    const auto St = Online::GetLoginStatus();

    Ui->text_wrapped(Ui->user,
                     "Sign in to the SplatPC community server. Your identity and session token are saved next to the "
                     "game.");
    Ui->separator(Ui->user);

    Ui->begin_disabled(Ui->user, St.Connecting);
    Ui->input_text(Ui->user, "Pseudo", "2-10 chars", F.Pseudo, sizeof(F.Pseudo));
    Ui->input_text(Ui->user, "Server (IP:Port)", "IP:Port", F.Server, sizeof(F.Server));
    Ui->input_text(Ui->user, "Register URL", "https://...", F.RegisterUrl, sizeof(F.RegisterUrl));
    Ui->input_text(Ui->user, "NNCS1 IP", "optional", F.Nncs1, sizeof(F.Nncs1));
    Ui->input_text(Ui->user, "NNCS2 IP", "optional", F.Nncs2, sizeof(F.Nncs2));
    Ui->end_disabled(Ui->user);

    Ui->separator(Ui->user);
    char Buf[256]{};
    if (St.HasIdentity)
        std::snprintf(Buf, sizeof(Buf), "Identity (online_identity.ini): PID %08X", St.Pid);
    else
        std::snprintf(Buf, sizeof(Buf), "Identity (online_identity.ini): auto-created on connect");
    Ui->text(Ui->user, Buf);

    if (!St.Message.empty()) {
        Ui->separator(Ui->user);
        if (St.Connecting)
            Ui->text_colored(Ui->user, 1.0f, 0.85f, 0.35f, 1.0f, St.Message.c_str());
        else if (St.HasError)
            Ui->text_colored(Ui->user, 1.0f, 0.45f, 0.45f, 1.0f, St.Message.c_str());
        else
            Ui->text_colored(Ui->user, 0.4f, 1.0f, 0.5f, 1.0f, St.Message.c_str());
        if (!St.Detail.empty()) Ui->text_wrapped(Ui->user, St.Detail.c_str());
    }

    Ui->separator(Ui->user);
    Ui->begin_disabled(Ui->user, St.Connecting);
    if (Ui->button(Ui->user, St.Connecting ? "Connecting..." : "Connect & Save Tokens", 0.0f)) {
        F.Submitted = true;
        Online::StartInteractiveLogin({F.Pseudo, F.Server, F.RegisterUrl, F.Nncs1, F.Nncs2});
    }
    if (StartupMode) {
        Ui->same_line(Ui->user);
        if (Ui->button(Ui->user, "Play Offline", 0.0f)) {
            Online::SetSessionOffline(true);
            Ui->end_disabled(Ui->user);
            return SPLATMOD_MENU_BACK;
        }
    }
    if (St.HasSavedToken || St.HasRegistered) {
        Ui->same_line(Ui->user);
        if (Ui->button(Ui->user, "Clear Saved Tokens", 0.0f)) Online::ClearSavedTokens();
    }
    Ui->end_disabled(Ui->user);

    if (StartupMode && F.Submitted && !St.Connecting && St.LoggedIn && !St.HasError) {
        F.Submitted = false;
        return SPLATMOD_MENU_BACK;
    }
    return SPLATMOD_MENU_STAY;
}

static int DrawOnlineTab(const SplatModUi* Ui, void*) {
    return DrawOnlineLoginUi(Ui, false);
}
static int DrawStartupModal(const SplatModUi* Ui, void*) {
    return DrawOnlineLoginUi(Ui, true);
}

static int DrawControlsTab(const SplatModUi* Ui, void*) {
    auto V = Settings::Get();
    bool Dirty = false;

    Ui->separator_text(Ui->user, "Mouse & Gyro");
    Dirty |= Ui->checkbox(Ui->user, "Direct Mouse Aim (1:1)", &V.MouseDirect);
    Dirty |= Ui->slider_int(Ui->user, "Mouse Sensitivity", &V.MouseSensitivity, 25, 400, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Controller Gyro", &V.Gyro);
    Dirty |= Ui->slider_int(Ui->user, "Gyro Sensitivity", &V.GyroSensitivity, 25, 300, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Invert Gyro Pitch", &V.GyroInvertPitch);
    Dirty |= Ui->checkbox(Ui->user, "Disable auto downward tilt", &V.DisableAutoPitch);

    Ui->separator_text(Ui->user, "Audio & General");
    Dirty |= Ui->slider_int(Ui->user, "Master Volume", &V.Volume, 0, 100, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Controller Rumble", &V.Rumble);
    Dirty |= Ui->checkbox(Ui->user, "Confirm on Quit", &V.ConfirmQuit);

    Ui->separator(Ui->user);
    if (Ui->button(Ui->user, "Edit Key & Controller Bindings...", 0.0f)) {
        Renderer::Ui::OpenSettingsTab("Keybinds");
    }
    if (Ui->button(Ui->user, "Reset Key & Pad Bindings to Defaults", 0.0f)) {
        Settings::DefaultBindings(V.Keys, V.Pad);
        Dirty = true;
    }
    if (Dirty) Settings::Set(V);
    Ui->text_wrapped(Ui->user, "Customize bindings in the Keybinds menu; changes are persisted in settings.ini.");
    return SPLATMOD_MENU_STAY;
}

} // namespace Detail

void RegisterDefaultMenuTabs() {
    Renderer::Ui::RegisterSettingsTab("Controls", &Detail::DrawControlsTab, nullptr, nullptr);
    Renderer::Ui::RegisterSettingsTab("Keybinds", &Detail::DrawKeybindsTab, nullptr, nullptr);
    Renderer::Ui::RegisterSettingsTab("Friends", &Detail::DrawFriendsTab, &Detail::FriendsTabStatus, nullptr);
    Renderer::Ui::RegisterSettingsTab("Online Account", &Detail::DrawOnlineTab, nullptr, nullptr);
    Renderer::Ui::RegisterSettingsTab("amiibo", &Detail::DrawAmiiboTab, nullptr, nullptr);
}

void SyncStartupLoginModal() {
    if (Online::NeedsStartupLogin()) Renderer::Ui::SetStartupModal(&Detail::DrawStartupModal, nullptr, true);
}

} // namespace SplatPortEngine::Runtime
