#pragma once

#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"
#include "Online/Backends/SplatPcServer/Net/PrudpCrypto.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

inline constexpr uint32_t RmcResultOk = 0x00010001u;
inline constexpr uint32_t RmcErrorBadUser = 0x80030064u;
inline constexpr uint32_t RmcErrorPseudoTaken = 0x800300F0u;
inline constexpr uint32_t RmcErrorPseudoInvalid = 0x800300F1u;
inline constexpr uint16_t NexProtoAuth = 10u;
inline constexpr uint16_t NexProtoVersion = 100u;

class NexStreamWriter {
public:
    void WriteU8(uint8_t Value);
    void WriteU16(uint16_t Value);
    void WriteU32(uint32_t Value);
    void WriteText(const std::string& Text);
    const std::vector<uint8_t>& Bytes() const { return Buffer; }

private:
    std::vector<uint8_t> Buffer;
};

class NexStreamReader {
public:
    explicit NexStreamReader(std::span<const uint8_t> Bytes) : Data(Bytes) {}

    bool Ok() const { return !Failed; }
    uint8_t ReadU8();
    uint16_t ReadU16();
    uint32_t ReadU32();
    bool ReadBool();
    std::string ReadText();
    std::span<const uint8_t> Rest() const { return Data.subspan(Pos); }

private:
    std::span<const uint8_t> Take(size_t Count);

    std::span<const uint8_t> Data;
    size_t Pos{0};
    bool Failed{false};
};

// Minimal PRUDP V1 + RMC client for port 1 (Auth + Version) on SplatRecompServer.
class PrudpAuthClient {
public:
    PrudpAuthClient() = default;
    ~PrudpAuthClient();

    PrudpAuthClient(const PrudpAuthClient&) = delete;
    PrudpAuthClient& operator=(const PrudpAuthClient&) = delete;

    bool Connect(uint32_t ServerAddrHost, uint16_t ServerPortHost, std::chrono::milliseconds Timeout,
                 std::string& OutError);
    void Disconnect();
    bool IsConnected() const { return Connected; }

    bool Call(uint16_t Proto, uint32_t Method, std::span<const uint8_t> Params, uint32_t& OutResultCode,
              std::vector<uint8_t>& OutBody, std::chrono::milliseconds Timeout, std::string& OutError);

private:
    struct Frame {
        uint8_t SrcPort{0};
        uint8_t SrcKind{10u};
        uint8_t DstPort{0};
        uint8_t DstKind{10u};
        uint8_t Type{0};
        uint16_t Flags{0};
        uint8_t Session{0};
        uint8_t Sub{0};
        uint16_t Seq{0};
        uint8_t Frag{0};
        uint8_t Minor{4u};
        uint32_t Funcs{0};
        uint8_t MaxSub{0};
        std::array<uint8_t, 16> ConnSig{};
        uint16_t Unrel{0};
        std::vector<uint8_t> Payload;
    };

    std::vector<uint8_t> BuildPacket(const Frame& Pkt, std::span<const uint8_t> ConnSig) const;
    bool VerifyAndDecode(std::span<const uint8_t> Raw, std::span<const uint8_t> ExpectedSig, Frame& Out) const;
    bool ParsePrudpHeader(std::span<const uint8_t> Raw, Frame& Out, size_t& OutOptSize, size_t& OutPaySize) const;
    bool ParsePrudpOptions(std::span<const uint8_t> Opts, Frame& Out) const;
    bool ReceiveExpectedReply(std::vector<uint8_t>& Raw, Frame& Reply, std::chrono::milliseconds Wait);
    int HandleAuthReply(Frame& Reply, uint16_t SentSeq, bool& Acked, std::vector<uint8_t>& OutMsg,
                        std::string& OutError);
    void ApplyPrudpOption(uint8_t Id, std::span<const uint8_t> Body, Frame& Out) const;
    bool AwaitHandshakeReply(std::span<const uint8_t> Outbound, std::span<const uint8_t> ExpectedSig,
                             uint8_t ExpectedType, std::chrono::steady_clock::time_point Deadline, Frame& OutReply);
    bool SendBytes(std::span<const uint8_t> Bytes);
    bool ReceiveDatagram(std::vector<uint8_t>& Out, std::chrono::milliseconds Wait);

    HostSocket Socket{InvalidHostSocket};
    uint32_t ServerAddress{0};
    uint16_t ServerPort{0};
    uint8_t SrcPort{15};
    uint8_t ClientSession{0};
    uint8_t ServerSession{0};
    uint8_t NegotiatedMinor{4};
    uint16_t NextSendSeq{2};
    uint16_t NextRecvSeq{1};
    uint32_t NextCallId{1};
    std::array<uint8_t, 16> ClientConnSig{};
    std::array<uint8_t, 16> ServerConnSig{};
    std::array<uint8_t, 16> AccessDigest{};
    std::array<uint8_t, 4> AccessSum{};
    std::unique_ptr<Rc4Cipher> TxCipher;
    std::unique_ptr<Rc4Cipher> RxCipher;
    std::vector<uint8_t> RxReassembly;
    bool Connected{false};
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
