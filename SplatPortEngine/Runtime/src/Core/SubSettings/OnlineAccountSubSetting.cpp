#include "Core/SubSettings/OnlineAccountSubSetting.hpp"
#include "Online/OnlineBoot.hpp"
#include "Online/OnlineIdentity.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace SplatPortEngine::Runtime::Detail {

namespace {

void CopyField(char* Dst, size_t Cap, const std::string& Src) {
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

LoginFormState& GetLoginForm() {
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

int DrawOnlineLoginUi(const SplatModUi* Ui, bool StartupMode) {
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

} // namespace

int DrawOnlineStartupModal(const SplatModUi* Ui, void*) {
    if (!Ui) return SPLATMOD_MENU_STAY;
    return DrawOnlineLoginUi(Ui, true);
}

std::string_view OnlineAccountSubSetting::Title() const {
    return "Online Account";
}

int OnlineAccountSubSetting::SortOrder() const {
    return 400;
}

Renderer::Ui::SubSettingAction OnlineAccountSubSetting::Draw(const Renderer::Ui::SubSettingContext& Context) {
    if (!Context.ModUi) return Renderer::Ui::SubSettingAction::Stay;
    return Renderer::Ui::SubSettingActionFromModResult(DrawOnlineLoginUi(Context.ModUi, false));
}

} // namespace SplatPortEngine::Runtime::Detail
