#include "IpcTransport.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace SplatPortEngine::Mods::DiscordRpc {

static constexpr uint32_t MaxFrameBytes = 1024u * 1024u;

#if defined(_WIN32)

static HANDLE ToNativeHandle(intptr_t HandleValue) {
    return reinterpret_cast<HANDLE>(HandleValue);
}

static bool TryOpenWindowsPipe(intptr_t& HandleValue) {
    for (int Index = 0; Index < 10; ++Index) {
        const std::string PipeName = "\\\\.\\pipe\\discord-ipc-" + std::to_string(Index);
        HANDLE Pipe =
            CreateFileA(PipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (Pipe != INVALID_HANDLE_VALUE) {
            DWORD Mode = PIPE_READMODE_BYTE;
            SetNamedPipeHandleState(Pipe, &Mode, nullptr, nullptr);
            HandleValue = reinterpret_cast<intptr_t>(Pipe);
            return true;
        }
    }
    return false;
}

#else

static std::vector<std::string> CollectRuntimeDirectories() {
    std::vector<std::string> Dirs;
    const char* EnvVars[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};

    for (const char* VarName : EnvVars) {
        const char* Value = std::getenv(VarName);
        if (!Value || !*Value) continue;
        Dirs.emplace_back(Value);
        if (std::strcmp(VarName, "XDG_RUNTIME_DIR") == 0) {
            Dirs.emplace_back(std::string(Value) + "/app/com.discordapp.Discord");
            Dirs.emplace_back(std::string(Value) + "/snap.discord");
        }
    }

    Dirs.emplace_back("/tmp");
    return Dirs;
}

static bool TryConnectSocket(const std::string& SocketPath, intptr_t& OutHandle) {
    sockaddr_un Addr{};
    if (SocketPath.size() >= sizeof(Addr.sun_path)) return false;

    const int Fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (Fd < 0) return false;

    Addr.sun_family = AF_UNIX;
    std::memcpy(Addr.sun_path, SocketPath.c_str(), SocketPath.size() + 1);

    if (::connect(Fd, reinterpret_cast<const sockaddr*>(&Addr), sizeof(Addr)) == 0) {
        OutHandle = static_cast<intptr_t>(Fd);
        return true;
    }

    ::close(Fd);
    return false;
}

#endif

IpcTransport::~IpcTransport() {
    Close();
}

bool IpcTransport::Open() {
    Close();

#if defined(_WIN32)
    return TryOpenWindowsPipe(HandleValue);
#else
    const std::vector<std::string> Dirs = CollectRuntimeDirectories();
    for (const std::string& Dir : Dirs) {
        for (int Index = 0; Index < 10; ++Index) {
            const std::string SocketPath = Dir + "/discord-ipc-" + std::to_string(Index);
            if (TryConnectSocket(SocketPath, HandleValue)) return true;
        }
    }
    return false;
#endif
}

void IpcTransport::Close() {
    if (!IsOpen()) return;

#if defined(_WIN32)
    CloseHandle(ToNativeHandle(HandleValue));
#else
    ::close(static_cast<int>(HandleValue));
#endif
    HandleValue = -1;
}

bool IpcTransport::IsOpen() const {
    return HandleValue != -1;
}

uint32_t IpcTransport::CurrentProcessId() {
#if defined(_WIN32)
    return static_cast<uint32_t>(GetCurrentProcessId());
#else
    return static_cast<uint32_t>(::getpid());
#endif
}

bool IpcTransport::WriteAll(const void* Data, uint32_t ByteCount) {
    if (!IsOpen()) return false;

    const char* Cursor = static_cast<const char*>(Data);
    uint32_t Remaining = ByteCount;

#if defined(_WIN32)
    HANDLE Pipe = ToNativeHandle(HandleValue);
    while (Remaining > 0) {
        DWORD Written = 0;
        if (!WriteFile(Pipe, Cursor, Remaining, &Written, nullptr) || Written == 0) return false;
        Remaining -= Written;
        Cursor += Written;
    }
    return true;
#else
    const int Fd = static_cast<int>(HandleValue);
#ifdef MSG_NOSIGNAL
    constexpr int SendFlags = MSG_NOSIGNAL;
#else
    constexpr int SendFlags = 0;
#endif
    while (Remaining > 0) {
        const ssize_t Sent = ::send(Fd, Cursor, Remaining, SendFlags);
        if (Sent < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (Sent == 0) return false;
        Remaining -= static_cast<uint32_t>(Sent);
        Cursor += Sent;
    }
    return true;
#endif
}

bool IpcTransport::ReadAll(void* Data, uint32_t ByteCount, unsigned TimeoutMs) {
    if (!IsOpen()) return false;

    char* Cursor = static_cast<char*>(Data);
    uint32_t Remaining = ByteCount;
    const auto StartTime = std::chrono::steady_clock::now();

#if defined(_WIN32)
    HANDLE Pipe = ToNativeHandle(HandleValue);
    while (Remaining > 0) {
        DWORD BytesAvail = 0;
        if (!PeekNamedPipe(Pipe, nullptr, 0, nullptr, &BytesAvail, nullptr)) return false;

        if (BytesAvail > 0) {
            const DWORD ToRead = Remaining < BytesAvail ? Remaining : BytesAvail;
            DWORD BytesRead = 0;
            if (!ReadFile(Pipe, Cursor, ToRead, &BytesRead, nullptr) || BytesRead == 0) return false;
            Remaining -= BytesRead;
            Cursor += BytesRead;
        } else {
            const auto Elapsed =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - StartTime)
                    .count();
            if (Elapsed > static_cast<long long>(TimeoutMs)) return false;
            Sleep(20);
        }
    }
    return true;
#else
    const int Fd = static_cast<int>(HandleValue);
    while (Remaining > 0) {
        const auto ElapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - StartTime).count();
        if (ElapsedMs > static_cast<long long>(TimeoutMs)) return false;

        const int WaitMs = static_cast<int>(static_cast<long long>(TimeoutMs) - ElapsedMs);
        pollfd Pfd{Fd, POLLIN, 0};
        const int Ready = ::poll(&Pfd, 1, WaitMs > 0 ? WaitMs : 1);
        if (Ready < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (Ready == 0) return false;
        if ((Pfd.revents & POLLIN) == 0) return false;

        const ssize_t Received = ::recv(Fd, Cursor, Remaining, 0);
        if (Received < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (Received == 0) return false;
        Remaining -= static_cast<uint32_t>(Received);
        Cursor += Received;
    }
    return true;
#endif
}

bool IpcTransport::WriteFrame(uint32_t Opcode, const std::string& Payload) {
    IpcHeader Header{Opcode, static_cast<uint32_t>(Payload.size())};
    if (!WriteAll(&Header, sizeof(Header))) return false;
    if (Payload.empty()) return true;
    return WriteAll(Payload.data(), static_cast<uint32_t>(Payload.size()));
}

bool IpcTransport::ReadFrame(uint32_t& OutOpcode, std::string& OutPayload, unsigned TimeoutMs) {
    IpcHeader Header{};
    if (!ReadAll(&Header, sizeof(Header), TimeoutMs)) return false;

    OutOpcode = Header.Opcode;
    OutPayload.clear();

    if (Header.Length == 0) return true;
    if (Header.Length > MaxFrameBytes) return false;

    OutPayload.resize(Header.Length);
    return ReadAll(OutPayload.data(), Header.Length, TimeoutMs);
}

} // namespace SplatPortEngine::Mods::DiscordRpc
