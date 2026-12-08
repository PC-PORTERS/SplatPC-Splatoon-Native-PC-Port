#include "Core/SubSettings/FriendsSubSetting.hpp"
#include "Online/OnlineIdentity.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace SplatPortEngine::Runtime::Detail {

namespace {

double NowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool ReadWholeFile(const std::filesystem::path& Path, std::string& Out) {
    std::ifstream In(Path);
    if (!In) return false;
    std::ostringstream Ss;
    Ss << In.rdbuf();
    Out = Ss.str();
    return true;
}

void SendFriendCmd(const char* File, const std::string& Value) {
    const auto Dir = Online::GetFriendsDirectory();
    if (Dir.empty() || Value.empty()) return;
    const auto Tmp = Dir / (std::string(File) + ".tmp");
    {
        std::ofstream Out(Tmp, std::ios::trunc);
        Out << Value << '\n';
    }
    std::error_code Ec;
    std::filesystem::rename(Tmp, Dir / File, Ec);
}

void RefreshFriends(FriendsUiState& S) {
    const double Now = NowSec();
    const auto Dir = Online::GetFriendsDirectory();
    if (Dir.empty() || Now - S.LastReadSec < 1.0) return;
    S.LastReadSec = Now;

    std::string Text;
    if (ReadWholeFile(Dir / "state.res", Text)) {
        S.Rows.clear();
        S.Requests.clear();
        S.Message.clear();
        std::istringstream Lines(Text);
        for (std::string Line; std::getline(Lines, Line);) {
            if (!Line.empty() && Line.back() == '\r') Line.pop_back();
            if (Line.rfind("msg|", 0) == 0) {
                S.Message = Line.substr(4);
            } else if (Line.rfind("request|", 0) == 0) {
                const auto Sep = Line.find('|', 8);
                if (Sep == std::string::npos) continue;
                FriendRequest Req{Line.substr(8, Sep - 8), Line.substr(Sep + 1)};
                if (const auto It = S.Answered.find(Req.Pid); It == S.Answered.end() || Now - It->second >= 15.0) {
                    S.Requests.push_back(std::move(Req));
                }
            } else if (Line.rfind("friend|", 0) == 0) {
                const auto A = Line.find('|', 7);
                const auto B = (A == std::string::npos) ? A : Line.find('|', A + 1);
                if (B != std::string::npos) {
                    S.Rows.push_back({Line.substr(7, A - 7), Line.substr(A + 1, B - A - 1), Line.substr(B + 1) == "1"});
                }
            }
        }
        std::erase_if(S.Answered, [&](const auto& E) { return Now - E.second >= 15.0; });
    }
    for (const char* Name : {"add.res", "remove.res", "accept.res", "decline.res"}) {
        if (!ReadWholeFile(Dir / Name, Text)) continue;
        std::error_code Ec;
        std::filesystem::remove(Dir / Name, Ec);
        const auto A = Text.find('|');
        const auto B = (A == std::string::npos) ? A : Text.find('|', A + 1);
        if (B == std::string::npos) continue;
        std::string DetailText = Text.substr(B + 1);
        while (!DetailText.empty() && (DetailText.back() == '\n' || DetailText.back() == '\r')) DetailText.pop_back();
        S.Result = Text.substr(A + 1, B - A - 1) + ": " + DetailText;
    }
}

} // namespace

std::string_view FriendsSubSetting::Title() const {
    return "Friends";
}

const char* FriendsSubSetting::StatusBadge() const {
    return Online::GetOnlineConfig().Online ? "(online)" : "(offline)";
}

int FriendsSubSetting::SortOrder() const {
    return 300;
}

Renderer::Ui::SubSettingAction FriendsSubSetting::Draw(const Renderer::Ui::SubSettingContext& Context) {
    const SplatModUi* Ui = Context.ModUi;
    if (!Ui) return Renderer::Ui::SubSettingAction::Stay;

    const auto Cfg = Online::GetOnlineConfig();
    if (!Cfg.Online || Online::GetFriendsDirectory().empty()) {
        Ui->text_wrapped(Ui->user, "Online mode is off. Open Online Account to sign in or configure your server.");
        return Renderer::Ui::SubSettingAction::Stay;
    }

    RefreshFriends(State);
    char Header[256]{};
    std::snprintf(Header, sizeof(Header), "Pseudo: %s  |  PID: %08x  |  Server: %s:%u", Online::GetPseudo().c_str(),
                  Online::GetLocalIdentity().Pid, Cfg.Host.c_str(), unsigned(Cfg.Port));
    Ui->text(Ui->user, Header);
    Ui->separator(Ui->user);
    Ui->input_text(Ui->user, "Friend pseudo", "pseudo", State.Input, sizeof(State.Input));
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Add", 0.0f) && State.Input[0]) {
        SendFriendCmd("add.cmd", State.Input);
        State.Result = "searching...";
        State.Input[0] = '\0';
    }
    if (!State.Result.empty()) Ui->text_wrapped(Ui->user, State.Result.c_str());
    if (!State.Message.empty()) Ui->text_colored(Ui->user, 1.0f, 0.55f, 0.35f, 1.0f, State.Message.c_str());

    if (!State.Requests.empty()) {
        Ui->separator_text(Ui->user, "Friend Requests");
        for (size_t I = 0; I < State.Requests.size(); ++I) {
            const auto Req = State.Requests[I];
            Ui->text(Ui->user, Req.Name.c_str());
            Ui->same_line(Ui->user);
            const std::string AccLbl = "Accept##" + Req.Pid;
            const std::string DecLbl = "Decline##" + Req.Pid;
            const bool Acc = Ui->button(Ui->user, AccLbl.c_str(), 0.0f);
            Ui->same_line(Ui->user);
            const bool Dec = Ui->button(Ui->user, DecLbl.c_str(), 0.0f);
            if (Acc || Dec) {
                SendFriendCmd(Acc ? "accept.cmd" : "decline.cmd", Req.Pid);
                State.Answered[Req.Pid] = NowSec();
                State.Result = Req.Name + (Acc ? ": accepting..." : ": declining...");
                State.Requests.erase(State.Requests.begin() + static_cast<std::ptrdiff_t>(I));
                break;
            }
        }
    }

    Ui->separator_text(Ui->user, "Friends");
    if (State.Rows.empty()) Ui->text(Ui->user, "No friends yet.");
    for (size_t I = 0; I < State.Rows.size(); ++I) {
        const auto& Row = State.Rows[I];
        if (Row.Online)
            Ui->text_colored(Ui->user, 0.4f, 1.0f, 0.5f, 1.0f, (Row.Name + " (online)").c_str());
        else
            Ui->text_colored(Ui->user, 0.6f, 0.6f, 0.6f, 1.0f, (Row.Name + " (offline)").c_str());
        Ui->same_line(Ui->user);
        const std::string RmLbl = "Remove##" + std::to_string(I);
        if (Ui->button(Ui->user, RmLbl.c_str(), 0.0f)) SendFriendCmd("remove.cmd", Row.Name);
    }
    return Renderer::Ui::SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Runtime::Detail
