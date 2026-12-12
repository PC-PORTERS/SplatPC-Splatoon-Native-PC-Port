#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"
#include "Utils/Binary.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace PrudpCodecDetail {

constexpr uint8_t Magic0 = 0xEAu;
constexpr uint8_t Magic1 = 0xD0u;
constexpr uint8_t StreamKind = 10u;
constexpr uint8_t ServerMinor = 4u;

constexpr uint8_t TypeSyn = 0u;
constexpr uint8_t TypeConnect = 1u;
constexpr uint8_t TypeData = 2u;

constexpr uint8_t OptSupport = 0u;
constexpr uint8_t OptConnSig = 1u;
constexpr uint8_t OptFragId = 2u;
constexpr uint8_t OptUnrelSeq = 3u;
constexpr uint8_t OptMaxStream = 4u;

constexpr size_t HeadSize = 30u;

void AppendOption(std::vector<uint8_t>& Out, uint8_t Id, std::span<const uint8_t> Body) {
    Out.push_back(Id);
    Out.push_back(static_cast<uint8_t>(Body.size()));
    Out.insert(Out.end(), Body.begin(), Body.end());
}

} // namespace PrudpCodecDetail

void NexStreamWriter::WriteU8(uint8_t Value) {
    Buffer.push_back(Value);
}

void NexStreamWriter::WriteU16(uint16_t Value) {
    const size_t Offset = Buffer.size();
    Buffer.resize(Offset + 2u);
    Utils::WriteLe16(Buffer.data() + Offset, Value);
}

void NexStreamWriter::WriteU32(uint32_t Value) {
    const size_t Offset = Buffer.size();
    Buffer.resize(Offset + 4u);
    Utils::WriteLe32(Buffer.data() + Offset, Value);
}

void NexStreamWriter::WriteText(const std::string& Text) {
    WriteU16(static_cast<uint16_t>(Text.size() + 1u));
    Buffer.insert(Buffer.end(), Text.begin(), Text.end());
    Buffer.push_back(0u);
}

std::span<const uint8_t> NexStreamReader::Take(size_t Count) {
    if (Failed || Count > Data.size() - Pos) {
        Failed = true;
        return {};
    }
    auto Slice = Data.subspan(Pos, Count);
    Pos += Count;
    return Slice;
}

uint8_t NexStreamReader::ReadU8() {
    const auto Slice = Take(1u);
    return Slice.empty() ? 0u : Slice[0];
}

uint16_t NexStreamReader::ReadU16() {
    const auto Slice = Take(2u);
    return Slice.empty() ? 0u : Utils::ReadLe16(Slice.data());
}

uint32_t NexStreamReader::ReadU32() {
    const auto Slice = Take(4u);
    return Slice.empty() ? 0u : Utils::ReadLe32(Slice.data());
}

bool NexStreamReader::ReadBool() {
    return ReadU8() != 0u;
}

std::string NexStreamReader::ReadText() {
    const uint16_t Size = ReadU16();
    if (Failed || Size == 0u) return {};
    const auto Slice = Take(Size);
    if (Failed) return {};
    size_t Len = Slice.size();
    if (Len > 0u && Slice[Len - 1u] == 0u) --Len;
    return std::string(reinterpret_cast<const char*>(Slice.data()), Len);
}

std::vector<uint8_t> PrudpAuthClient::BuildPacket(const Frame& Pkt, std::span<const uint8_t> ConnSig) const {
    std::vector<uint8_t> Opts;
    if (Pkt.Type == PrudpCodecDetail::TypeSyn || Pkt.Type == PrudpCodecDetail::TypeConnect) {
        uint8_t Support[4]{};
        Utils::WriteLe32(Support, static_cast<uint32_t>(Pkt.Minor) | (Pkt.Funcs << 8));
        PrudpCodecDetail::AppendOption(Opts, PrudpCodecDetail::OptSupport, Support);
        PrudpCodecDetail::AppendOption(Opts, PrudpCodecDetail::OptConnSig, Pkt.ConnSig);
        if (Pkt.Type == PrudpCodecDetail::TypeConnect) {
            uint8_t Unrel[2]{};
            Utils::WriteLe16(Unrel, Pkt.Unrel);
            PrudpCodecDetail::AppendOption(Opts, PrudpCodecDetail::OptUnrelSeq, Unrel);
        }
        PrudpCodecDetail::AppendOption(Opts, PrudpCodecDetail::OptMaxStream, std::span<const uint8_t>(&Pkt.MaxSub, 1u));
    } else if (Pkt.Type == PrudpCodecDetail::TypeData) {
        PrudpCodecDetail::AppendOption(Opts, PrudpCodecDetail::OptFragId, std::span<const uint8_t>(&Pkt.Frag, 1u));
    }

    std::array<uint8_t, 12> Head{};
    Head[0] = 1u;
    Head[1] = static_cast<uint8_t>(Opts.size());
    Utils::WriteLe16(Head.data() + 2u, static_cast<uint16_t>(Pkt.Payload.size()));
    Head[4] = static_cast<uint8_t>(Pkt.SrcPort | (Pkt.SrcKind << 4));
    Head[5] = static_cast<uint8_t>(Pkt.DstPort | (Pkt.DstKind << 4));
    Utils::WriteLe16(Head.data() + 6u, static_cast<uint16_t>(Pkt.Type | (Pkt.Flags << 4)));
    Head[8] = Pkt.Session;
    Head[9] = Pkt.Sub;
    Utils::WriteLe16(Head.data() + 10u, Pkt.Seq);

    std::vector<uint8_t> SignInput;
    SignInput.reserve(8u + AccessSum.size() + ConnSig.size() + Opts.size() + Pkt.Payload.size());
    SignInput.insert(SignInput.end(), Head.begin() + 4, Head.end());
    SignInput.insert(SignInput.end(), AccessSum.begin(), AccessSum.end());
    SignInput.insert(SignInput.end(), ConnSig.begin(), ConnSig.end());
    SignInput.insert(SignInput.end(), Opts.begin(), Opts.end());
    SignInput.insert(SignInput.end(), Pkt.Payload.begin(), Pkt.Payload.end());
    const auto Sig = HmacMd5(AccessDigest, SignInput);

    std::vector<uint8_t> Out;
    Out.reserve(2u + Head.size() + Sig.size() + Opts.size() + Pkt.Payload.size());
    Out.push_back(PrudpCodecDetail::Magic0);
    Out.push_back(PrudpCodecDetail::Magic1);
    Out.insert(Out.end(), Head.begin(), Head.end());
    Out.insert(Out.end(), Sig.begin(), Sig.end());
    Out.insert(Out.end(), Opts.begin(), Opts.end());
    Out.insert(Out.end(), Pkt.Payload.begin(), Pkt.Payload.end());
    return Out;
}

bool PrudpAuthClient::ParsePrudpHeader(std::span<const uint8_t> Raw, Frame& Out, size_t& OutOptSize,
                                       size_t& OutPaySize) const {
    if (Raw.size() < PrudpCodecDetail::HeadSize || Raw[0] != PrudpCodecDetail::Magic0 ||
        Raw[1] != PrudpCodecDetail::Magic1 || Raw[2] != 1u) {
        return false;
    }
    OutOptSize = Raw[3];
    OutPaySize = Utils::ReadLe16(Raw.data() + 4u);
    if (Raw.size() < PrudpCodecDetail::HeadSize + OutOptSize + OutPaySize) return false;

    const uint16_t Kind = Utils::ReadLe16(Raw.data() + 8u);
    Out = {};
    Out.SrcPort = Raw[6] & 0xFu;
    Out.SrcKind = Raw[6] >> 4;
    Out.DstPort = Raw[7] & 0xFu;
    Out.DstKind = Raw[7] >> 4;
    Out.Type = static_cast<uint8_t>(Kind & 0xFu);
    Out.Flags = Kind >> 4;
    Out.Session = Raw[10];
    Out.Sub = Raw[11];
    Out.Seq = Utils::ReadLe16(Raw.data() + 12u);
    return true;
}

void PrudpAuthClient::ApplyPrudpOption(uint8_t Id, std::span<const uint8_t> Body, Frame& Out) const {
    if (Id == PrudpCodecDetail::OptSupport && Body.size() == 4u) {
        const uint32_t Support = Utils::ReadLe32(Body.data());
        Out.Minor = static_cast<uint8_t>(Support & 0xFFu);
        Out.Funcs = Support >> 8;
    } else if (Id == PrudpCodecDetail::OptConnSig && Body.size() == 16u) {
        std::memcpy(Out.ConnSig.data(), Body.data(), 16u);
    } else if (Id == PrudpCodecDetail::OptFragId && Body.size() == 1u) {
        Out.Frag = Body[0];
    } else if (Id == PrudpCodecDetail::OptUnrelSeq && Body.size() == 2u) {
        Out.Unrel = Utils::ReadLe16(Body.data());
    } else if (Id == PrudpCodecDetail::OptMaxStream && Body.size() == 1u) {
        Out.MaxSub = Body[0];
    }
}

bool PrudpAuthClient::ParsePrudpOptions(std::span<const uint8_t> Opts, Frame& Out) const {
    size_t Pos = 0;
    while (Pos < Opts.size()) {
        if (Pos + 2u > Opts.size()) return false;
        const uint8_t Id = Opts[Pos];
        const size_t Len = Opts[Pos + 1u];
        Pos += 2u;
        if (Pos + Len > Opts.size()) return false;
        ApplyPrudpOption(Id, Opts.subspan(Pos, Len), Out);
        Pos += Len;
    }
    return true;
}

bool PrudpAuthClient::VerifyAndDecode(std::span<const uint8_t> Raw, std::span<const uint8_t> ExpectedSig,
                                      Frame& Out) const {
    size_t OptSize = 0, PaySize = 0;
    if (!ParsePrudpHeader(Raw, Out, OptSize, PaySize)) return false;

    const auto Opts = Raw.subspan(PrudpCodecDetail::HeadSize, OptSize);
    const auto Payload = Raw.subspan(PrudpCodecDetail::HeadSize + OptSize, PaySize);
    if (!ParsePrudpOptions(Opts, Out)) return false;

    std::vector<uint8_t> SignInput;
    SignInput.reserve(8u + AccessSum.size() + ExpectedSig.size() + Opts.size() + Payload.size());
    SignInput.insert(SignInput.end(), Raw.begin() + 6, Raw.begin() + 14);
    SignInput.insert(SignInput.end(), AccessSum.begin(), AccessSum.end());
    SignInput.insert(SignInput.end(), ExpectedSig.begin(), ExpectedSig.end());
    SignInput.insert(SignInput.end(), Opts.begin(), Opts.end());
    SignInput.insert(SignInput.end(), Payload.begin(), Payload.end());
    const auto WantSig = HmacMd5(AccessDigest, SignInput);
    if (std::memcmp(WantSig.data(), Raw.data() + 14, 16u) != 0) return false;

    Out.Payload.assign(Payload.begin(), Payload.end());
    return true;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
