#pragma once

#include "Online/Backends/SplatPcServer/HttpTransport.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends {

class FriendsRelay {
public:
    FriendsRelay(HttpTransport& Transport, uint32_t Pid, std::string Password, std::string Pseudo,
                 std::filesystem::path GameDir, std::filesystem::path FriendsDir, nlohmann::json Client);

    void SetInitialToken(std::string Token) { Token_ = std::move(Token); }
    void SetTokenCallback(std::function<void(const std::string&)> Cb) { OnToken_ = std::move(Cb); }
    const std::string& Token() const { return Token_; }

    void ClaimPseudo();
    void Step();
    const std::string& Message() const { return Message_; }
    void SetRefusalPause(std::chrono::steady_clock::duration Pause) { RefusalPause_ = Pause; }

private:
    using Friends = std::vector<std::pair<std::string, std::string>>;

    HttpReply Call(const std::string& Route, nlohmann::json Body);
    bool EnsureSession();
    Friends LoadList() const;
    void SaveList(const Friends& List) const;
    bool TakeCommand(const char* Name, std::string& Text) const;
    void Answer(const char* Name, const std::string& Code, const std::string& Pseudo, const std::string& Text) const;
    void HandleAdd(const std::string& Text, Friends& List);
    std::pair<std::string, std::string> RequestFriend(const std::string& Pid);
    void HandleRemove(const std::string& Text, Friends& List);
    void HandleAnswer(const std::string& Text, Friends& List, bool Accept);
    void ReadRequests(const nlohmann::json& AnswerBody, const Friends& List);
    void Cycle();
    void WriteFriendFiles();

    HttpTransport& Transport_;
    uint32_t Pid_{0};
    std::string Password_;
    std::string Pseudo_;
    std::filesystem::path Dir_;
    std::filesystem::path ListPath_;
    nlohmann::json Client_;
    std::string Token_;
    std::string Message_;
    std::chrono::steady_clock::duration RefusalPause_{std::chrono::minutes(5)};
    std::chrono::steady_clock::time_point RefusedUntil_{};
    std::map<std::string, std::pair<std::string, std::string>> Online_;
    Friends Requests_;
    std::function<void(const std::string&)> OnToken_;
};

std::string SanitizeName(const std::string& Utf8);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends
