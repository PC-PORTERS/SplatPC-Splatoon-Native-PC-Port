#include "Online/Backends/SplatPcServer/Friends/FriendsRelay.hpp"
#include "Online/Backends/SplatPcServer/Friends/FriendsRelayDetail.hpp"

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

void FriendsRelay::HandleRemove(const std::string& Text, Friends& List) {
    const std::string Wanted = RelayDetail::Lower(RelayDetail::Strip(Text));
    for (auto It = List.begin(); It != List.end(); ++It) {
        if (Wanted != It->first && Wanted != RelayDetail::Lower(It->second)) continue;
        const auto [Pid, Name] = *It;
        List.erase(It);
        SaveList(List);
        if (EnsureSession()) Call("cancel", {{"token", Token_}, {"pid", Pid}});
        Answer("remove.res", "ok", Name, "removed");
        return;
    }
    Answer("remove.res", "notfound", Wanted, "not in your list");
}

void FriendsRelay::HandleAnswer(const std::string& Text, Friends& List, bool Accept) {
    const char* Result = Accept ? "accept.res" : "decline.res";
    const std::string Wanted = RelayDetail::Lower(RelayDetail::Strip(Text));
    const auto Match = std::find_if(Requests_.begin(), Requests_.end(), [&](const auto& R) {
        return Wanted == R.first || Wanted == RelayDetail::Lower(R.second);
    });
    if (Match == Requests_.end()) return Answer(Result, "notfound", Wanted, "no such request");
    const auto [Pid, Name] = *Match;
    const bool Known = std::any_of(List.begin(), List.end(), [&](const auto& F) { return F.first == Pid; });
    if (Accept && !Known && List.size() >= 100u) return Answer(Result, "full", Name, "the list holds 100 friends");
    if (!EnsureSession()) return Answer(Result, "error", Name, Message_);
    const HttpReply R = Call("answer", {{"token", Token_}, {"pid", Pid}, {"accept", Accept}});
    if (R.Status == 401) {
        Token_.clear();
        return Answer(Result, "error", Name, "session expired, try again");
    }
    if (R.Status != 200 && R.Status != 404)
        return Answer(Result, "error", Name, R.Status == 0 ? "server unreachable" : "error");
    Requests_.erase(std::find(Requests_.begin(), Requests_.end(), std::make_pair(Pid, Name)));
    if (R.Status == 404) return Answer(Result, "gone", Name, "this request is gone");
    if (Accept) {
        if (!Known)
            List.emplace_back(Pid, Name);
        else
            for (auto& F : List) {
                if (F.first == Pid) F.second = Name;
            }
        SaveList(List);
    }
    Answer(Result, "ok", Name, Accept ? "accepted, you are friends now" : "declined");
}

void FriendsRelay::ReadRequests(const Json& Body, const Friends& List) {
    Friends Received;
    const Json Reqs = Body.value("requests", Json::array());
    if (Reqs.is_array()) {
        for (const auto& Item : Reqs) {
            if (!Item.is_object()) continue;
            const std::string Pid = TextOf(Item.value("pid", Json("")));
            if (!std::regex_match(Pid, RelayDetail::PidRegex())) continue;
            const std::string Name = SanitizeName(TextOf(Item.value("name", Json("Ami"))));
            if (std::any_of(List.begin(), List.end(), [&](const auto& F) { return F.first == Pid; }))
                Call("answer", {{"token", Token_}, {"pid", Pid}, {"accept", true}});
            else
                Received.emplace_back(Pid, Name);
        }
    }
    Requests_ = Received;
}

void FriendsRelay::Step() {
    try {
        Cycle();
    } catch (const std::exception&) {
        Message_ = "relay error";
    }
}

void FriendsRelay::Cycle() {
    Friends List = LoadList();
    std::string Command;
    if (TakeCommand("add.cmd", Command)) HandleAdd(Command, List);
    if (TakeCommand("remove.cmd", Command)) HandleRemove(Command, List);
    if (TakeCommand("accept.cmd", Command)) HandleAnswer(Command, List, true);
    if (TakeCommand("decline.cmd", Command)) HandleAnswer(Command, List, false);

    char Own[16];
    std::snprintf(Own, sizeof(Own), "%08x.txt", Pid_);
    const auto Values = RelayDetail::ReadKv(Dir_ / Own);
    std::string Mode = Values.count("mode") ? Values.at("mode") : "";
    if (!std::regex_match(Mode, RelayDetail::ModeRegex())) Mode.clear();

    Json Pids = Json::array();
    for (const auto& F : List) Pids.push_back(F.first);
    bool Reachable = false;
    if (EnsureSession()) {
        HttpReply R = Call("presence", {{"token", Token_}, {"mode", Mode}, {"friends", Pids}});
        if (R.Status == 401) {
            Token_.clear();
            if (EnsureSession()) R = Call("presence", {{"token", Token_}, {"mode", Mode}, {"friends", Pids}});
        }
        if (R.Status == 200) {
            Reachable = true;
            Message_.clear();
            Online_.clear();
            const Json Arr = R.Body.value("friends", Json::array());
            if (Arr.is_array()) {
                for (const auto& Item : Arr) {
                    if (!Item.is_object()) continue;
                    const std::string Pid = TextOf(Item.value("pid", Json("")));
                    if (!std::regex_match(Pid, RelayDetail::PidRegex())) continue;
                    const Json M = Item.value("mode", Json());
                    const std::string ItemMode =
                        M.is_string() && !M.get<std::string>().empty() ? M.get<std::string>() : RelayDetail::ZeroMode();
                    Online_[Pid] = {TextOf(Item.value("name", Json("Ami"))), ItemMode};
                }
            }
            ReadRequests(R.Body, List);
        } else if (R.Status == 401) {
            Token_.clear();
            Message_ = "session expired";
        } else {
            Message_ = R.Status == 0 ? "server unreachable" : "error " + std::to_string(R.Status);
        }
    }
    if (!Reachable) {
        Online_.clear();
        Requests_.clear();
    }
    WriteFriendFiles();
    Friends ByName = List;
    std::stable_sort(ByName.begin(), ByName.end(), [](const auto& A, const auto& B) {
        return RelayDetail::Lower(A.second) < RelayDetail::Lower(B.second);
    });
    std::string Lines;
    for (const auto& [Pid, Name] : ByName)
        Lines += "friend|" + Pid + "|" + Name + "|" + (Online_.count(Pid) ? "1" : "0") + "\n";
    for (const auto& [Pid, Name] : Requests_) Lines += "request|" + Pid + "|" + Name + "\n";
    Lines += "msg|" + Message_ + "\n";
    RelayDetail::WriteAtomic(Dir_ / "state.res", Lines);
}

void FriendsRelay::WriteFriendFiles() {
    char Own[16];
    std::snprintf(Own, sizeof(Own), "%08x.txt", Pid_);
    for (const auto& [Pid, Entry] : Online_) {
        RelayDetail::WriteAtomic(Dir_ / (Pid + ".txt"), "pid=" + Pid + "\nname=" + SanitizeName(Entry.first) +
                                                            "\nmode=" + Entry.second + "\n");
    }
    std::error_code Ec;
    for (const auto& File : std::filesystem::directory_iterator(Dir_, Ec)) {
        const std::string Entry = File.path().filename().string();
        if (Entry.size() != 12 || Entry.compare(8, 4, ".txt") != 0 ||
            !std::regex_match(Entry.substr(0, 8), RelayDetail::PidRegex()) || Entry == Own)
            continue;
        if (!Online_.count(Entry.substr(0, 8))) std::filesystem::remove(File.path(), Ec);
    }
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends
