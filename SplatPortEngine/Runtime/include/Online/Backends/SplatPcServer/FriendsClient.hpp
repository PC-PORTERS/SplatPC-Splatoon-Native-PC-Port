#pragma once

#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"

#include "cstdint"
#include "filesystem"
#include "mutex"
#include "string"
#include "thread"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Native friends client
class FriendsClient {
public:
    FriendsClient();
    ~FriendsClient();

    void Start(uint32_t ServerAddrHost, uint16_t ServerPortHost, uint32_t Pid, std::string Password, std::string Pseudo,
               std::filesystem::path FriendsDir);
    void Stop();

private:
    struct Entry {
        uint32_t Pid{0};
        std::string PidHex;
        std::string Name;
        std::string Mode;
        bool Online{false};
        bool Mutual{false};
    };

    static const int MaxEntries = 128;

    void Run();
    void Step();
    int LookupTarget(const std::string& Pseudo, uint32_t& Target, std::string& Name, uint8_t& Flags,
                     std::string& Error);
    bool CallPresenceWithRetry(const std::string& Mode, uint8_t& OutKind, std::string& Out, int& Status);
    bool ParsePresence(const std::string& Out);
    bool Login(std::string& Error);
    bool Call(uint8_t Kind, const std::string& Payload, uint8_t& OutKind, std::string& OutPayload, int& OutStatus);
    bool CallAuthed(uint8_t Kind, const std::string& Payload, uint8_t& OutKind, std::string& OutPayload,
                    int& OutStatus);
    void SyncFromServer();
    void WriteFriendFiles();
    void HandleAdd(const std::string& Text);
    void HandleRemove(const std::string& Text);
    void HandleAnswer(const std::string& Text, bool Accept);
    std::string TakeCommand(const char* Name) const;
    void Answer(const char* Name, const std::string& Code, const std::string& Pseudo, const std::string& Text) const;
    std::string ReadOwnMode() const;
    bool EnsureSession();
    bool WaitOrStop();
    bool EnsureSocket();
    void CloseSocket();
    void WriteState();
    void RemoveStaleFriendFiles();

    std::thread Worker;
    std::mutex Mutex;
    bool StopRequested{false};

    Net::HostSocket Socket{Net::InvalidHostSocket};
    uint32_t ServerAddrHost{0};
    uint16_t ServerPortHost{0};
    uint32_t Pid{0};
    std::string Password;
    std::string Pseudo;
    std::filesystem::path Dir;
    std::string Token;
    std::string Message;
    Entry List[MaxEntries]{};
    int ListCount{0};
    Entry Requests[MaxEntries]{};
    int RequestCount{0};
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
