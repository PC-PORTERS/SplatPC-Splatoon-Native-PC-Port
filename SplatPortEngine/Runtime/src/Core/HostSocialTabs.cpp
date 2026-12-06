#include "Cafe/NnNfp.hpp"
#include "Online/OnlineIdentity.hpp"
#include "SplatModApi.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Detail {

struct FriendRow {
    std::string Pid, Name;
    bool Online{false};
};

struct FriendRequest {
    std::string Pid, Name;
};

struct FriendsUiState {
    std::vector<FriendRow> Rows;
    std::vector<FriendRequest> Requests;
    std::map<std::string, double> Answered;
    std::string Message, Result;
    double LastReadSec{-10.0};
    char Input[16]{};
};

struct AmiiboUiState {
    std::filesystem::path Dir{"amiibo"};
    std::vector<std::filesystem::path> Folders, Dumps;
    bool Listed{false};
    char PathInput[1024]{};
    std::string Error;
};

static double NowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static bool ReadWholeFile(const std::filesystem::path& Path, std::string& Out) {
    std::ifstream In(Path);
    if (!In) return false;
    std::ostringstream Ss;
    Ss << In.rdbuf();
    Out = Ss.str();
    return true;
}

static void SendFriendCmd(const char* File, const std::string& Value) {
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

static void RefreshFriends(FriendsUiState& S) {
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
                const auto A = Line.find('|', 7), B = (A == std::string::npos) ? A : Line.find('|', A + 1);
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
        const auto A = Text.find('|'), B = (A == std::string::npos) ? A : Text.find('|', A + 1);
        if (B == std::string::npos) continue;
        std::string Detail = Text.substr(B + 1);
        while (!Detail.empty() && (Detail.back() == '\n' || Detail.back() == '\r')) Detail.pop_back();
        S.Result = Text.substr(A + 1, B - A - 1) + ": " + Detail;
    }
}

const char* FriendsTabStatus(void*) {
    return Online::GetOnlineConfig().Online ? "(online)" : "(offline)";
}

int DrawFriendsTab(const SplatModUi* Ui, void*) {
    static FriendsUiState S;
    const auto Cfg = Online::GetOnlineConfig();
    if (!Cfg.Online || Online::GetFriendsDirectory().empty()) {
        Ui->text_wrapped(Ui->user, "Online mode is off. Open Online Account to sign in or configure your server.");
        return SPLATMOD_MENU_STAY;
    }
    RefreshFriends(S);
    char Header[256]{};
    std::snprintf(Header, sizeof(Header), "Pseudo: %s  |  PID: %08x  |  Server: %s:%u", Online::GetPseudo().c_str(),
                  Online::GetLocalIdentity().Pid, Cfg.Host.c_str(), unsigned(Cfg.Port));
    Ui->text(Ui->user, Header);
    Ui->separator(Ui->user);
    Ui->input_text(Ui->user, "Friend pseudo", "pseudo", S.Input, sizeof(S.Input));
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Add", 0.0f) && S.Input[0]) {
        SendFriendCmd("add.cmd", S.Input);
        S.Result = "searching...";
        S.Input[0] = '\0';
    }
    if (!S.Result.empty()) Ui->text_wrapped(Ui->user, S.Result.c_str());
    if (!S.Message.empty()) Ui->text_colored(Ui->user, 1.0f, 0.55f, 0.35f, 1.0f, S.Message.c_str());

    if (!S.Requests.empty()) {
        Ui->separator_text(Ui->user, "Friend Requests");
        for (size_t I = 0; I < S.Requests.size(); ++I) {
            const auto Req = S.Requests[I];
            Ui->text(Ui->user, Req.Name.c_str());
            Ui->same_line(Ui->user);
            const std::string AccLbl = "Accept##" + Req.Pid, DecLbl = "Decline##" + Req.Pid;
            const bool Acc = Ui->button(Ui->user, AccLbl.c_str(), 0.0f);
            Ui->same_line(Ui->user);
            const bool Dec = Ui->button(Ui->user, DecLbl.c_str(), 0.0f);
            if (Acc || Dec) {
                SendFriendCmd(Acc ? "accept.cmd" : "decline.cmd", Req.Pid);
                S.Answered[Req.Pid] = NowSec();
                S.Result = Req.Name + (Acc ? ": accepting..." : ": declining...");
                S.Requests.erase(S.Requests.begin() + static_cast<ptrdiff_t>(I));
                break;
            }
        }
    }

    Ui->separator_text(Ui->user, "Friends");
    if (S.Rows.empty()) Ui->text(Ui->user, "No friends yet.");
    for (size_t I = 0; I < S.Rows.size(); ++I) {
        const auto& Row = S.Rows[I];
        if (Row.Online)
            Ui->text_colored(Ui->user, 0.4f, 1.0f, 0.5f, 1.0f, (Row.Name + " (online)").c_str());
        else
            Ui->text_colored(Ui->user, 0.6f, 0.6f, 0.6f, 1.0f, (Row.Name + " (offline)").c_str());
        Ui->same_line(Ui->user);
        const std::string RmLbl = "Remove##" + std::to_string(I);
        if (Ui->button(Ui->user, RmLbl.c_str(), 0.0f)) SendFriendCmd("remove.cmd", Row.Name);
    }
    return SPLATMOD_MENU_STAY;
}

static void ListAmiiboDir(AmiiboUiState& B) {
    std::error_code Ec;
    std::filesystem::create_directories("amiibo", Ec);
    B.Dir = std::filesystem::absolute(B.Dir, Ec);
    B.Folders.clear();
    B.Dumps.clear();
    for (std::filesystem::directory_iterator It(B.Dir, std::filesystem::directory_options::skip_permission_denied, Ec),
         End;
         !Ec && It != End; It.increment(Ec)) {
        if (It->is_directory(Ec))
            B.Folders.push_back(It->path());
        else if (It->path().extension() == ".bin" || It->path().extension() == ".BIN")
            B.Dumps.push_back(It->path());
    }
    std::sort(B.Folders.begin(), B.Folders.end());
    std::sort(B.Dumps.begin(), B.Dumps.end());
    B.Listed = true;
}

static bool PlaceAmiibo(AmiiboUiState& B, const std::filesystem::path& File) {
    Cafe::NfpTag Tag;
    if (!Cafe::NfpLoadDump(File, Tag, B.Error)) return false;
    B.Error.clear();
    B.Dir = File.parent_path();
    B.Listed = false;
    if (Cafe::NfpTouch(Tag)) {
        Renderer::Ui::SetMenuOpen(false);
        return true;
    }
    return false;
}

int DrawAmiiboTab(const SplatModUi* Ui, void*) {
    static AmiiboUiState B;
    if (!B.Listed) ListAmiiboDir(B);
    Ui->text_wrapped(Ui->user, "Choose an amiibo dump (.bin) to place on the GamePad NFC touchpoint.");
    Ui->text(Ui->user, B.Dir.string().c_str());
    Ui->input_text(Ui->user, "Dump path", "or paste .bin path", B.PathInput, sizeof(B.PathInput));
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Open", 0.0f) && B.PathInput[0]) {
        std::string P = B.PathInput;
        std::erase(P, '"');
        if (PlaceAmiibo(B, P)) return SPLATMOD_MENU_BACK;
    }
    if (!B.Error.empty()) Ui->text_colored(Ui->user, 0.95f, 0.4f, 0.4f, 1.0f, B.Error.c_str());
    Ui->separator(Ui->user);

    if (B.Dir.has_parent_path() && B.Dir.parent_path() != B.Dir && Ui->button(Ui->user, "[..]", 0.0f)) {
        B.Dir = B.Dir.parent_path();
        ListAmiiboDir(B);
    }
    for (const auto& Dir : B.Folders) {
        const std::string Lbl = "[" + Dir.filename().string() + "]";
        if (Ui->button(Ui->user, Lbl.c_str(), 0.0f)) {
            B.Dir = Dir;
            ListAmiiboDir(B);
        }
    }
    for (const auto& Dump : B.Dumps) {
        if (Ui->button(Ui->user, Dump.filename().string().c_str(), 0.0f)) {
            if (PlaceAmiibo(B, Dump)) return SPLATMOD_MENU_BACK;
        }
    }
    if (B.Folders.empty() && B.Dumps.empty()) Ui->text(Ui->user, "No .bin files in this folder.");
    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Runtime::Detail
