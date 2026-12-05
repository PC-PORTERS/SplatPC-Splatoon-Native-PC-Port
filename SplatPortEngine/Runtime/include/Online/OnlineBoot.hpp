#pragma once

#include <cstdint>
#include <string>

namespace SplatPortEngine::Runtime::Online {

struct LoginFormValues {
    std::string Pseudo;
    std::string Server;
    std::string RegisterUrl;
    std::string Nncs1;
    std::string Nncs2;
};

struct LoginStatus {
    bool Connecting{false};
    bool LoggedIn{false};
    bool HasError{false};
    std::string Message;
    std::string Detail;
    uint32_t Pid{0};
    bool HasIdentity{false};
    bool HasRegistered{false};
    bool HasSavedToken{false};
};

struct NexToken {
    std::string Host;
    std::string NexPassword;
    std::string Token;
    uint16_t Port{0};
};

void OnlineBoot();
void OnlineShutdown();
bool NeedsStartupLogin();
LoginFormValues CurrentLoginForm();
LoginStatus GetLoginStatus();
void StartInteractiveLogin(const LoginFormValues& Form);
void ClearSavedTokens();
bool FetchAccountNexToken(const std::string& AccountUrl, uint32_t GameServerId, uint32_t Pid,
                          const std::string& Password, NexToken& Out, std::string& ErrorOut);

} // namespace SplatPortEngine::Runtime::Online
