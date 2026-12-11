#include "Online/Backends/SplatPcServer/Friends/FriendsRelay.hpp"
#include "Online/Backends/SplatPcServer/Friends/FriendsRelayDetail.hpp"
#include "Online/Backends/SplatPcServer/Identity.hpp"

#include <algorithm>
#include <cstdio>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends {

using Json = nlohmann::json;

static std::string TextOf(const Json& V) {
    if (V.is_string()) return V.get<std::string>();
    if (V.is_null()) return "None";
    if (V.is_boolean()) return V.get<bool>() ? "True" : "False";
    return V.dump();
}

std::string SanitizeName(const std::string& Utf8) {
    std::string Out;
    for (size_t I = 0; I < Utf8.size() && Out.size() < 10;) {
        const unsigned char C = static_cast<unsigned char>(Utf8[I]);
        size_t Len = C < 0x80 ? 1 : (C >> 5) == 6 ? 2 : (C >> 4) == 14 ? 3 : (C >> 3) == 30 ? 4 : 1;
        if (I + Len > Utf8.size()) Len = 1;
        const bool Allowed = Len == 1 && (std::isalnum(C) || C == ' ' || C == '_' || C == '.' || C == '-');
        Out += Allowed ? char(C) : '?';
        I += Len;
    }
    return Out;
}

FriendsRelay::FriendsRelay(HttpTransport& Transport, uint32_t Pid, std::string Password, std::string Pseudo,
                           std::filesystem::path GameDir, std::filesystem::path FriendsDir, Json Client)
    : Transport_(Transport), Pid_(Pid), Password_(std::move(Password)), Pseudo_(std::move(Pseudo)),
      Dir_(std::move(FriendsDir)), ListPath_(GameDir / "friends.txt"), Client_(std::move(Client)) {
    std::error_code Ec;
    std::filesystem::create_directories(Dir_, Ec);
}

HttpReply FriendsRelay::Call(const std::string& Route, Json Body) {
    return Transport_.Post(Route, Body);
}

bool FriendsRelay::EnsureSession() {
    if (!Token_.empty()) return true;
    if (std::chrono::steady_clock::now() < RefusedUntil_) return false;
    const HttpReply R =
        Call("session", {{"pid", FormatPidPrefixed(Pid_)}, {"password", Password_}, {"client", Client_}});
    const Json Tok = R.Body.value("token", Json());
    if (R.Status == 200 && Tok.is_string() && !Tok.get<std::string>().empty()) {
        Token_ = Tok.get<std::string>();
        if (OnToken_) OnToken_(Token_);
        return true;
    }
    const Json Err = R.Body.value("error", Json());
    const std::string Text = RelayDetail::OneLine(Err.is_string() ? Err.get<std::string>() : "").substr(0, 200);
    if (R.Status == 426) {
        // The server refuses this game version: retrying every cycle would only hammer it.
        Message_ = Text.empty() ? "This game version is refused by the server." : Text;
        RefusedUntil_ = std::chrono::steady_clock::now() + RefusalPause_;
    } else {
        Message_ = R.Status == 0 ? "server unreachable" : (Text.empty() ? "sign-in refused" : Text);
    }
    return false;
}

void FriendsRelay::ClaimPseudo() {
    if (Pseudo_.empty()) return;
    const HttpReply R =
        Call("pseudo", {{"pid", FormatPidPrefixed(Pid_)}, {"password", Password_}, {"pseudo", Pseudo_}});
    if (R.Status == 200) return;
    const std::string Fallback = R.Status == 0 ? "server unreachable" : "error " + std::to_string(R.Status);
    Message_ = "pseudo: " + (R.Body.contains("error") ? TextOf(R.Body["error"]) : Fallback);
}

FriendsRelay::Friends FriendsRelay::LoadList() const {
    Friends List;
    const std::string Text = RelayDetail::ReadText(ListPath_);
    size_t Start = 0;
    while (Start < Text.size()) {
        size_t End = Text.find('\n', Start);
        if (End == std::string::npos) End = Text.size();
        const std::string Line = RelayDetail::Strip(Text.substr(Start, End - Start));
        const size_t Space = Line.find(' ');
        if (Space != std::string::npos && std::regex_match(Line.substr(0, Space), RelayDetail::PidRegex())) {
            const std::string Pid = Line.substr(0, Space), Name = RelayDetail::Strip(Line.substr(Space + 1));
            auto It = std::find_if(List.begin(), List.end(), [&](const auto& F) { return F.first == Pid; });
            if (It == List.end())
                List.emplace_back(Pid, Name);
            else
                It->second = Name;
        }
        Start = End + 1;
    }
    return List;
}

void FriendsRelay::SaveList(const Friends& List) const {
    Friends Sorted = List;
    std::sort(Sorted.begin(), Sorted.end());
    std::string Text;
    for (const auto& [Pid, Name] : Sorted) Text += Pid + " " + Name + "\n";
    RelayDetail::WriteAtomic(ListPath_, Text);
}

bool FriendsRelay::TakeCommand(const char* Name, std::string& Text) const {
    const auto Path = Dir_ / Name;
    std::error_code Ec;
    if (!std::filesystem::exists(Path, Ec)) return false;
    Text = RelayDetail::Strip(RelayDetail::ReadText(Path));
    std::filesystem::remove(Path, Ec);
    return true;
}

void FriendsRelay::Answer(const char* Name, const std::string& Code, const std::string& Pseudo,
                          const std::string& Text) const {
    RelayDetail::WriteAtomic(Dir_ / Name, Code + "|" + Pseudo + "|" + Text + "\n");
}

void FriendsRelay::HandleAdd(const std::string& Text, Friends& List) {
    const std::string Pseudo = RelayDetail::Strip(Text);
    if (!std::regex_match(Pseudo, RelayDetail::PseudoRegex()))
        return Answer("add.res", "invalid", Pseudo, "2 to 10 characters: letters, digits, space, _ - .");
    if (!EnsureSession()) return Answer("add.res", "error", Pseudo, Message_);
    const HttpReply Found = Call("lookup", {{"token", Token_}, {"pseudo", Pseudo}});
    if (Found.Status == 401) {
        Token_.clear();
        return Answer("add.res", "error", Pseudo, "session expired, try again");
    }
    if (Found.Status == 429) return Answer("add.res", "error", Pseudo, "too many searches, wait a moment");
    if (Found.Status != 200)
        return Answer("add.res", "error", Pseudo, Found.Status == 0 ? "server unreachable" : "error");
    const Json& Body = Found.Body;
    auto Flag = [&](const char* K) {
        return Body.contains(K) && Body[K].is_boolean() ? Body[K].get<bool>() : Body.contains(K) && !Body[K].is_null();
    };
    if (!Flag("found")) return Answer("add.res", "notfound", Pseudo, "no player has this pseudo");
    const std::string Name = TextOf(Body.value("pseudo", Json(Pseudo)));
    if (Flag("self")) return Answer("add.res", "self", Name, "this is you");
    const std::string Pid = TextOf(Body.value("pid", Json()));
    if (std::any_of(List.begin(), List.end(), [&](const auto& F) { return F.first == Pid; }))
        return Answer("add.res", "already", Name, "already in your list");
    if (List.size() >= 100u) return Answer("add.res", "full", Name, "the list holds 100 friends");
    const auto [Result, Problem] = RequestFriend(Pid);
    if (Result == "error") return Answer("add.res", "error", Name, Problem);
    List.emplace_back(Pid, Name);
    SaveList(List);
    const std::string State = Flag("online") ? "online now" : "not online now";
    const std::string FollowUp = Result == "sent"      ? "request sent"
                                 : Result == "friends" ? "you are friends"
                                                       : "pending";
    Answer("add.res", "ok", Name, "added (" + State + "); " + FollowUp);
}

std::pair<std::string, std::string> FriendsRelay::RequestFriend(const std::string& Pid) {
    const HttpReply R = Call("request", {{"token", Token_}, {"pid", Pid}});
    const Json State = R.Body.value("state", Json());
    if (R.Status == 200 && State.is_string() && (State == "sent" || State == "friends"))
        return {State.get<std::string>(), ""};
    if (R.Status == 401) {
        Token_.clear();
        return {"error", "session expired, try again"};
    }
    if (R.Status == 429) {
        const Json Err = R.Body.value("error", Json());
        const std::string T =
            Err.is_string() && !Err.get<std::string>().empty() ? Err.get<std::string>() : "rate limited";
        return {"error", T.substr(0, 80)};
    }
    return {"old", ""};
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends
