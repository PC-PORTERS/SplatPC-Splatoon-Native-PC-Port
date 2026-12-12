#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace PrudpRmcDetail {

constexpr uint8_t AuthServerPort = 1u;
constexpr uint8_t TypeData = 2u;
constexpr uint8_t TypeDisconnect = 3u;
constexpr uint16_t FlagAck = 0x001u;
constexpr uint16_t FlagReliable = 0x002u;
constexpr uint16_t FlagNeedAck = 0x004u;
constexpr uint16_t FlagHasSize = 0x008u;
constexpr auto RetryInterval = std::chrono::milliseconds(400);

bool ParseRmcReply(std::span<const uint8_t> Msg, uint16_t ExpectedProto, uint32_t ExpectedMethod,
                   uint32_t ExpectedCallId, uint32_t& OutResultCode, std::vector<uint8_t>& OutBody,
                   std::string& OutError) {
    NexStreamReader Reader(Msg);
    const uint32_t FrameSize = Reader.ReadU32();
    if (!Reader.Ok() || FrameSize != Msg.size() - 4u) {
        OutError = "Malformed RMC response frame.";
        return false;
    }
    const uint8_t First = Reader.ReadU8();
    const uint16_t ReplyProto = (First & 0x7Fu) == 0x7Fu ? Reader.ReadU16() : static_cast<uint16_t>(First & 0x7Fu);
    const bool Success = Reader.ReadBool();
    if (!Reader.Ok() || ReplyProto != ExpectedProto) {
        OutError = "Unexpected RMC protocol response.";
        return false;
    }
    if (!Success) {
        OutResultCode = Reader.ReadU32();
        const uint32_t ReplyCall = Reader.ReadU32();
        if (!Reader.Ok() || ReplyCall != ExpectedCallId) {
            OutError = "Malformed RMC error response.";
            return false;
        }
        return true;
    }
    const uint32_t ReplyCall = Reader.ReadU32();
    const uint32_t ReplyMethod = Reader.ReadU32();
    if (!Reader.Ok() || ReplyCall != ExpectedCallId || ReplyMethod != (ExpectedMethod | 0x8000u)) {
        OutError = "Unexpected RMC method response.";
        return false;
    }
    OutResultCode = Reader.ReadU32();
    if (!Reader.Ok()) {
        OutError = "Missing RMC result code.";
        return false;
    }
    const auto Tail = Reader.Rest();
    OutBody.assign(Tail.begin(), Tail.end());
    return true;
}

} // namespace PrudpRmcDetail

std::vector<uint8_t> BuildCallPlaintext(uint16_t Proto, uint32_t Method, uint32_t CallId,
                                        std::span<const uint8_t> Params) {
    NexStreamWriter Inner;
    if (Proto < 0x7Fu) {
        Inner.WriteU8(static_cast<uint8_t>(Proto | 0x80u));
    } else {
        Inner.WriteU8(0xFFu);
        Inner.WriteU16(Proto);
    }
    Inner.WriteU32(CallId);
    Inner.WriteU32(Method);
    NexStreamWriter Outer;
    Outer.WriteU32(static_cast<uint32_t>(Inner.Bytes().size() + Params.size()));
    std::vector<uint8_t> Plain = Outer.Bytes();
    Plain.insert(Plain.end(), Inner.Bytes().begin(), Inner.Bytes().end());
    Plain.insert(Plain.end(), Params.begin(), Params.end());
    return Plain;
}

bool PrudpAuthClient::ReceiveExpectedReply(std::vector<uint8_t>& Raw, Frame& Reply, std::chrono::milliseconds Wait) {
    if (!ReceiveDatagram(Raw, Wait)) return false;
    if (!VerifyAndDecode(Raw, ClientConnSig, Reply)) return false;
    return Reply.SrcPort == PrudpRmcDetail::AuthServerPort && Reply.DstPort == SrcPort &&
           Reply.Session == ServerSession;
}

int PrudpAuthClient::HandleAuthReply(Frame& Reply, uint16_t SentSeq, bool& Acked, std::vector<uint8_t>& OutMsg,
                                     std::string& OutError) {
    if ((Reply.Flags & PrudpRmcDetail::FlagAck) != 0u) {
        if (Reply.Type == PrudpRmcDetail::TypeData && Reply.Seq == SentSeq) Acked = true;
        return 0;
    }
    if (Reply.Type == PrudpRmcDetail::TypeDisconnect) {
        Disconnect();
        OutError = "Server closed the auth connection.";
        return -1;
    }
    if ((Reply.Flags & PrudpRmcDetail::FlagNeedAck) != 0u) {
        Frame Ack{};
        Ack.SrcPort = SrcPort;
        Ack.DstPort = PrudpRmcDetail::AuthServerPort;
        Ack.Type = Reply.Type;
        Ack.Flags = PrudpRmcDetail::FlagAck;
        Ack.Session = ClientSession;
        Ack.Seq = Reply.Seq;
        Ack.Frag = Reply.Frag;
        SendBytes(BuildPacket(Ack, ServerConnSig));
    }
    if (Reply.Type != PrudpRmcDetail::TypeData || Reply.Seq != NextRecvSeq) return 0;
    ++NextRecvSeq;
    RxCipher->Transform(Reply.Payload);
    RxReassembly.insert(RxReassembly.end(), Reply.Payload.begin(), Reply.Payload.end());
    if (Reply.Frag != 0u) return 0;
    OutMsg = std::move(RxReassembly);
    RxReassembly.clear();
    return 1;
}

bool PrudpAuthClient::Call(uint16_t Proto, uint32_t Method, std::span<const uint8_t> Params, uint32_t& OutResultCode,
                           std::vector<uint8_t>& OutBody, std::chrono::milliseconds Timeout, std::string& OutError) {
    OutResultCode = 0u;
    OutBody.clear();
    OutError.clear();
    if (!Connected || !TxCipher || !RxCipher) {
        OutError = "UDP auth client is not connected.";
        return false;
    }

    const uint32_t CallId = NextCallId++;
    std::vector<uint8_t> Plain = BuildCallPlaintext(Proto, Method, CallId, Params);
    TxCipher->Transform(Plain);

    const uint16_t SentSeq = NextSendSeq++;
    Frame DataPkt{.SrcPort = SrcPort,
                  .DstPort = PrudpRmcDetail::AuthServerPort,
                  .Type = PrudpRmcDetail::TypeData,
                  .Flags = PrudpRmcDetail::FlagReliable | PrudpRmcDetail::FlagNeedAck | PrudpRmcDetail::FlagHasSize,
                  .Session = ClientSession,
                  .Seq = SentSeq,
                  .Payload = std::move(Plain)};
    const auto Wire = BuildPacket(DataPkt, ServerConnSig);

    const auto Deadline = std::chrono::steady_clock::now() + Timeout;
    auto LastSend = std::chrono::steady_clock::now() - PrudpRmcDetail::RetryInterval;
    bool Acked = false;
    while (std::chrono::steady_clock::now() < Deadline) {
        const auto Now = std::chrono::steady_clock::now();
        if (!Acked && Now - LastSend >= PrudpRmcDetail::RetryInterval) {
            SendBytes(Wire);
            LastSend = Now;
        }
        const auto Remaining = std::min(std::chrono::milliseconds(50),
                                        std::chrono::duration_cast<std::chrono::milliseconds>(Deadline - Now));
        std::vector<uint8_t> Raw;
        Frame Reply{};
        if (!ReceiveExpectedReply(Raw, Reply, std::max(Remaining, std::chrono::milliseconds(1)))) continue;
        std::vector<uint8_t> Msg;
        const int Handled = HandleAuthReply(Reply, SentSeq, Acked, Msg, OutError);
        if (Handled == 1)
            return PrudpRmcDetail::ParseRmcReply(Msg, Proto, Method, CallId, OutResultCode, OutBody, OutError);
        if (Handled < 0) return false;
    }

    OutError = "Auth request timed out.";
    return false;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
