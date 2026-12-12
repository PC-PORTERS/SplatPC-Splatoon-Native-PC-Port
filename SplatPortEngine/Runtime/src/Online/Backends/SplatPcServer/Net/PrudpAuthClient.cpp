#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPolicy.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace PrudpDetail {

constexpr uint8_t AuthServerPort = 1u;
constexpr uint8_t ServerMinor = 4u;

constexpr uint8_t TypeSyn = 0u;
constexpr uint8_t TypeConnect = 1u;
constexpr uint8_t TypeDisconnect = 3u;

constexpr uint16_t FlagAck = 0x001u;
constexpr uint16_t FlagReliable = 0x002u;
constexpr uint16_t FlagNeedAck = 0x004u;

constexpr size_t MaxDatagram = 2048u;
constexpr auto RetryInterval = std::chrono::milliseconds(400);
constexpr std::string_view AccessKey = "6f599f81";
constexpr std::string_view DefaultRc4Key = "CD&ML";

} // namespace PrudpDetail

PrudpAuthClient::~PrudpAuthClient() {
    Disconnect();
}

bool PrudpAuthClient::SendBytes(std::span<const uint8_t> Bytes) {
    if (Socket == InvalidHostSocket) return false;
    sockaddr_in Dest{};
    Dest.sin_family = AF_INET;
    Dest.sin_port = htons(ServerPort);
    Dest.sin_addr.s_addr = htonl(ServerAddress);
    const int Sent =
        static_cast<int>(::sendto(Socket, reinterpret_cast<const char*>(Bytes.data()), static_cast<int>(Bytes.size()),
                                  0, reinterpret_cast<sockaddr*>(&Dest), sizeof(Dest)));
    return Sent == static_cast<int>(Bytes.size());
}

bool PrudpAuthClient::ReceiveDatagram(std::vector<uint8_t>& Out, std::chrono::milliseconds Wait) {
    if (Socket == InvalidHostSocket) return false;
    fd_set ReadSet;
    FD_ZERO(&ReadSet);
    FD_SET(Socket, &ReadSet);
    const auto Us = std::chrono::duration_cast<std::chrono::microseconds>(Wait).count();
    timeval Tv{static_cast<long>(Us / 1000000), static_cast<long>(Us % 1000000)};
#if defined(_WIN32)
    const int Ready = ::select(0, &ReadSet, nullptr, nullptr, &Tv);
#else
    const int Ready = ::select(static_cast<int>(Socket) + 1, &ReadSet, nullptr, nullptr, &Tv);
#endif
    if (Ready <= 0 || !FD_ISSET(Socket, &ReadSet)) return false;

    std::array<uint8_t, PrudpDetail::MaxDatagram> Buf{};
    sockaddr_in Src{};
#if defined(_WIN32)
    int Size = sizeof(Src);
#else
    socklen_t Size = sizeof(Src);
#endif
    const int Received =
        static_cast<int>(::recvfrom(Socket, reinterpret_cast<char*>(Buf.data()), static_cast<int>(Buf.size()), 0,
                                    reinterpret_cast<sockaddr*>(&Src), &Size));
    if (Received <= 0 || ntohl(Src.sin_addr.s_addr) != ServerAddress || ntohs(Src.sin_port) != ServerPort) return false;
    Out.assign(Buf.begin(), Buf.begin() + Received);
    return true;
}

bool PrudpAuthClient::AwaitHandshakeReply(std::span<const uint8_t> Outbound, std::span<const uint8_t> ExpectedSig,
                                          uint8_t ExpectedType, std::chrono::steady_clock::time_point Deadline,
                                          Frame& OutReply) {
    auto LastSend = std::chrono::steady_clock::now() - PrudpDetail::RetryInterval;
    while (std::chrono::steady_clock::now() < Deadline) {
        const auto Now = std::chrono::steady_clock::now();
        if (Now - LastSend >= PrudpDetail::RetryInterval) {
            SendBytes(Outbound);
            LastSend = Now;
        }
        const auto Remaining = std::min(std::chrono::milliseconds(50),
                                        std::chrono::duration_cast<std::chrono::milliseconds>(Deadline - Now));
        std::vector<uint8_t> Raw;
        if (!ReceiveDatagram(Raw, std::max(Remaining, std::chrono::milliseconds(1)))) continue;
        Frame Reply{};
        if (!VerifyAndDecode(Raw, ExpectedSig, Reply)) continue;
        if (Reply.Type == ExpectedType && (Reply.Flags & PrudpDetail::FlagAck) != 0u &&
            Reply.SrcPort == PrudpDetail::AuthServerPort && Reply.DstPort == SrcPort) {
            OutReply = std::move(Reply);
            return true;
        }
    }
    return false;
}

bool PrudpAuthClient::Connect(uint32_t ServerAddrHost, uint16_t ServerPortHost, std::chrono::milliseconds Timeout,
                              std::string& OutError) {
    Disconnect();
    OutError.clear();
    if (!ServerAddrHost || !ServerPortHost) {
        OutError = "Invalid server endpoint.";
        return false;
    }
    EnsureSocketLibrary();
    const HostSocket Handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Handle == InvalidHostSocket || !SetNonBlocking(Handle)) {
        if (Handle != InvalidHostSocket) CloseHostSocket(Handle);
        OutError = "Cannot create UDP auth socket.";
        return false;
    }
    IgnoreUdpIcmpErrors(Handle);

    sockaddr_in Local{};
    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = htonl((ServerAddrHost >> 24) == 127u ? LoopbackAddress : 0u);
    if (::bind(Handle, reinterpret_cast<sockaddr*>(&Local), sizeof(Local)) != 0) {
        CloseHostSocket(Handle);
        OutError = "Cannot bind UDP auth socket.";
        return false;
    }
    Socket = Handle;
    ServerAddress = ServerAddrHost;
    ServerPort = ServerPortHost;

    const std::span<const uint8_t> KeyBytes(reinterpret_cast<const uint8_t*>(PrudpDetail::AccessKey.data()),
                                            PrudpDetail::AccessKey.size());
    AccessDigest = Md5Digest(KeyBytes);
    uint32_t Sum = 0;
    for (uint8_t Byte : KeyBytes) Sum += Byte;
    Utils::WriteLe32(AccessSum.data(), Sum);

    Utils::FillRandomBytes(ClientConnSig.data(), ClientConnSig.size());
    Utils::FillRandomBytes(&ClientSession, 1);
    if (ClientSession == 0u) ClientSession = 1u;

    const auto Deadline = std::chrono::steady_clock::now() + Timeout;
    Frame Syn{};
    Syn.SrcPort = SrcPort;
    Syn.DstPort = PrudpDetail::AuthServerPort;
    Syn.Type = PrudpDetail::TypeSyn;
    Syn.Flags = PrudpDetail::FlagNeedAck;
    Frame SynAck{};
    if (!AwaitHandshakeReply(BuildPacket(Syn, {}), {}, PrudpDetail::TypeSyn, Deadline, SynAck)) {
        Disconnect();
        OutError = "The server cannot be reached.";
        return false;
    }
    ServerConnSig = SynAck.ConnSig;
    NegotiatedMinor = std::min(SynAck.Minor, PrudpDetail::ServerMinor);

    Frame Hello{};
    Hello.SrcPort = SrcPort;
    Hello.DstPort = PrudpDetail::AuthServerPort;
    Hello.Type = PrudpDetail::TypeConnect;
    Hello.Flags = PrudpDetail::FlagReliable | PrudpDetail::FlagNeedAck;
    Hello.Session = ClientSession;
    Hello.Seq = 1u;
    Hello.Minor = NegotiatedMinor;
    Hello.ConnSig = ClientConnSig;
    Frame ConnAck{};
    if (!AwaitHandshakeReply(BuildPacket(Hello, ServerConnSig), ClientConnSig, PrudpDetail::TypeConnect, Deadline,
                             ConnAck)) {
        Disconnect();
        OutError = "UDP auth handshake timed out.";
        return false;
    }
    ServerSession = ConnAck.Session;

    const std::span<const uint8_t> Rc4Bytes(reinterpret_cast<const uint8_t*>(PrudpDetail::DefaultRc4Key.data()),
                                            PrudpDetail::DefaultRc4Key.size());
    TxCipher = std::make_unique<Rc4Cipher>(Rc4Bytes);
    RxCipher = std::make_unique<Rc4Cipher>(Rc4Bytes);
    NextSendSeq = 2u;
    NextRecvSeq = 1u;
    NextCallId = 1u;
    RxReassembly.clear();
    Connected = true;
    return true;
}

void PrudpAuthClient::Disconnect() {
    if (Connected && Socket != InvalidHostSocket) {
        Frame Bye{};
        Bye.SrcPort = SrcPort;
        Bye.DstPort = PrudpDetail::AuthServerPort;
        Bye.Type = PrudpDetail::TypeDisconnect;
        Bye.Session = ClientSession;
        Bye.Seq = NextSendSeq++;
        SendBytes(BuildPacket(Bye, ServerConnSig));
    }
    if (Socket != InvalidHostSocket) {
        CloseHostSocket(Socket);
        Socket = InvalidHostSocket;
    }
    TxCipher.reset();
    RxCipher.reset();
    RxReassembly.clear();
    Connected = false;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
