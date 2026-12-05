#pragma once

#include <cstdint>
#include <string>

namespace SplatPortEngine::Mods::DiscordRpc {

#pragma pack(push, 1)
struct IpcHeader {
    uint32_t Opcode;
    uint32_t Length;
};
#pragma pack(pop)

// Cross-platform transport for Discord's local IPC endpoint (named pipe on Windows, Unix socket on POSIX).
class IpcTransport {
public:
    IpcTransport() = default;
    ~IpcTransport();

    IpcTransport(const IpcTransport&) = delete;
    IpcTransport& operator=(const IpcTransport&) = delete;

    bool Open();
    void Close();
    bool IsOpen() const;

    bool WriteFrame(uint32_t Opcode, const std::string& Payload);
    bool ReadFrame(uint32_t& OutOpcode, std::string& OutPayload, unsigned TimeoutMs);

    static uint32_t CurrentProcessId();

private:
    bool WriteAll(const void* Data, uint32_t ByteCount);
    bool ReadAll(void* Data, uint32_t ByteCount, unsigned TimeoutMs);

    intptr_t HandleValue{-1};
};

} // namespace SplatPortEngine::Mods::DiscordRpc
