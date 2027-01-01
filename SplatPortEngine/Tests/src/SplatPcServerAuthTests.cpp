#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"
#include "Online/Backends/SplatPcServer/Net/PrudpCrypto.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils/Binary.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace SplatPortEngine::Tests {

namespace AuthTestsDetail {

namespace Net = Runtime::Online::Backends::SplatPcServer::Net;

class MockSplatRecompServer {
public:
    explicit MockSplatRecompServer(bool AllowVersion) : AllowVersion(AllowVersion) {
        Net::EnsureSocketLibrary();
        Sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        REQUIRE(Sock != Net::InvalidHostSocket);

        sockaddr_in Addr{};
        Addr.sin_family = AF_INET;
        Addr.sin_addr.s_addr = htonl(Net::LoopbackAddress);
        Addr.sin_port = 0;
        REQUIRE(::bind(Sock, reinterpret_cast<sockaddr*>(&Addr), sizeof(Addr)) == 0);

#if defined(_WIN32)
        int Len = sizeof(Addr);
#else
        socklen_t Len = sizeof(Addr);
#endif
        REQUIRE(::getsockname(Sock, reinterpret_cast<sockaddr*>(&Addr), &Len) == 0);
        BoundPort = ntohs(Addr.sin_port);

        const std::string AccessKey = "6f599f81";
        AccessDigest = Net::Md5Digest({reinterpret_cast<const uint8_t*>(AccessKey.data()), AccessKey.size()});
        uint32_t Sum = 0;
        for (char Ch : AccessKey) Sum += static_cast<uint8_t>(Ch);
        Utils::WriteLe32(AccessSum.data(), Sum);
        Worker = std::thread([this] { Run(); });
    }
    ~MockSplatRecompServer() {
        Stop.store(true);
        if (Sock != Net::InvalidHostSocket) Net::CloseHostSocket(Sock);
        if (Worker.joinable()) Worker.join();
    }

    uint16_t Port() const { return BoundPort; }
    bool SawVersionCheck() const { return VersionChecked.load(); }
    bool SawSignup() const { return SignedUp.load(); }
    bool SawRouter() const { return RouterRegistered.load(); }
    uint32_t RegisteredPid() const { return SignedUpPid.load(); }
    std::string RegisteredPseudo() const {
        std::lock_guard Lock(PseudoMutex);
        return SignedUpPseudo;
    }

private:
    std::vector<uint8_t> SignAndEncode(uint8_t DstPort, uint8_t Type, uint16_t Flags, uint8_t Session, uint16_t Seq,
                                       const std::vector<uint8_t>& Opts, const std::vector<uint8_t>& Payload,
                                       std::span<const uint8_t> SigKey) const {
        std::array<uint8_t, 12> Head{1u,      static_cast<uint8_t>(Opts.size()),
                                     0u,      0u,
                                     0xA1u,   static_cast<uint8_t>((DstPort & 0xFu) | 0xA0u),
                                     0u,      0u,
                                     Session, 0u,
                                     0u,      0u};
        Utils::WriteLe16(Head.data() + 2u, static_cast<uint16_t>(Payload.size()));
        Utils::WriteLe16(Head.data() + 6u, static_cast<uint16_t>(Type | (Flags << 4)));
        Utils::WriteLe16(Head.data() + 10u, Seq);

        std::vector<uint8_t> In(Head.begin() + 4, Head.end());
        In.insert(In.end(), AccessSum.begin(), AccessSum.end());
        In.insert(In.end(), SigKey.begin(), SigKey.end());
        In.insert(In.end(), Opts.begin(), Opts.end());
        In.insert(In.end(), Payload.begin(), Payload.end());
        const auto Sig = Net::HmacMd5(AccessDigest, In);

        std::vector<uint8_t> Out{0xEAu, 0xD0u};
        Out.insert(Out.end(), Head.begin(), Head.end());
        Out.insert(Out.end(), Sig.begin(), Sig.end());
        Out.insert(Out.end(), Opts.begin(), Opts.end());
        Out.insert(Out.end(), Payload.begin(), Payload.end());
        return Out;
    }

    static std::vector<uint8_t> SynConnectOpts(uint8_t Type, const std::array<uint8_t, 16>& Sig) {
        std::vector<uint8_t> Opts{0u, 4u, 4u, 0u, 0u, 0u, 1u, 16u};
        Opts.insert(Opts.end(), Sig.begin(), Sig.end());
        if (Type == 1u) Opts.insert(Opts.end(), {3u, 2u, 0u, 0u});
        Opts.insert(Opts.end(), {4u, 1u, 0u});
        return Opts;
    }

    void SendToPeer(const std::vector<uint8_t>& Data, const sockaddr_in& Dst, socklen_t Len) {
        ::sendto(Sock, reinterpret_cast<const char*>(Data.data()), static_cast<int>(Data.size()), 0,
                 reinterpret_cast<const sockaddr*>(&Dst), Len);
    }

    void HandleRouterPacket(const Net::DecodedRouterPacket& Sprt, const sockaddr_in& Src, socklen_t Len) {
        if (Sprt.Type != Net::RouterTypeRegister) return;
        RouterRegistered.store(true);
        SendToPeer(Net::EncodeRouterControl(Net::RouterTypeAck, Sprt.FirstId), Src, Len);
    }

    void HandleSynConnect(const uint8_t* Buf, size_t OptLen, uint8_t ClientPort, const sockaddr_in& Src, socklen_t Len,
                          Net::Rc4Cipher& Enc, Net::Rc4Cipher& Dec, std::array<uint8_t, 16>& ClientSig,
                          const std::array<uint8_t, 16>& ServerSig, uint16_t& ServerSeq,
                          const std::array<uint8_t, 5>& Rc4Key) {
        if (OptLen >= 24u) std::memcpy(ClientSig.data(), Buf + 38, 16u);
        Enc = Net::Rc4Cipher(Rc4Key);
        Dec = Net::Rc4Cipher(Rc4Key);
        ServerSeq = 1u;
        SendToPeer(SignAndEncode(ClientPort, 1u, 0x009u, 0x77u, 1u, SynConnectOpts(1u, {}), {}, ClientSig), Src, Len);
    }

    void HandleDataPacket(const uint8_t* Buf, size_t OptLen, size_t PayLen, uint8_t ClientPort, uint16_t Seq,
                          const sockaddr_in& Src, socklen_t Len, Net::Rc4Cipher& Dec, Net::Rc4Cipher& Enc,
                          const std::array<uint8_t, 16>& ClientSig, uint16_t& ServerSeq) {
        SendToPeer(SignAndEncode(ClientPort, 2u, 0x001u, 0x77u, Seq, {2u, 1u, 0u}, {}, ClientSig), Src, Len);
        std::vector<uint8_t> Pay(Buf + 30 + OptLen, Buf + 30 + OptLen + PayLen);
        Dec.Transform(Pay);
        Net::NexStreamReader In(Pay);
        (void)In.ReadU32();
        const uint16_t Proto = In.ReadU8() & 0x7Fu;
        const uint32_t CallId = In.ReadU32(), Method = In.ReadU32();

        Net::NexStreamWriter Body;
        Body.WriteU8(static_cast<uint8_t>(Proto));
        Body.WriteU8(1u);
        Body.WriteU32(CallId);
        Body.WriteU32(Method | 0x8000u);
        Body.WriteU32(Net::RmcResultOk);
        if (Proto == Net::NexProtoVersion && Method == 1u) {
            VersionChecked.store(true);
            Body.WriteU8(AllowVersion ? 1u : 0u);
            Body.WriteText(AllowVersion ? "0.2.0" : "outdated, latest is 0.2.0");
        } else if (Proto == Net::NexProtoAuth && Method == 10u) {
            SignedUpPid.store(In.ReadU32());
            (void)In.ReadText();
            {
                std::lock_guard Lock(PseudoMutex);
                SignedUpPseudo = In.ReadText();
            }
            SignedUp.store(true);
            Body.WriteText("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
            Body.WriteText("tok_mock");
        }
        Net::NexStreamWriter Frame;
        Frame.WriteU32(static_cast<uint32_t>(Body.Bytes().size()));
        std::vector<uint8_t> Clear = Frame.Bytes();
        Clear.insert(Clear.end(), Body.Bytes().begin(), Body.Bytes().end());
        Enc.Transform(Clear);
        SendToPeer(SignAndEncode(ClientPort, 2u, 0x00Eu, 0x77u, ServerSeq++, {2u, 1u, 0u}, Clear, ClientSig), Src, Len);
    }

    void Run() {
        Net::SetNonBlocking(Sock);
        const std::array<uint8_t, 5> Rc4Key{'C', 'D', '&', 'M', 'L'};
        Net::Rc4Cipher Enc(Rc4Key), Dec(Rc4Key);
        std::array<uint8_t, 16> ServerSig{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, ClientSig{};
        uint16_t ServerSeq = 1u;

        uint8_t Buf[2048]{};
        while (!Stop.load()) {
            sockaddr_in Src{};
#if defined(_WIN32)
            int Len = sizeof(Src);
#else
            socklen_t Len = sizeof(Src);
#endif
            const int N = static_cast<int>(::recvfrom(Sock, reinterpret_cast<char*>(Buf), sizeof(Buf), 0,
                                                      reinterpret_cast<sockaddr*>(&Src), &Len));
            if (N <= 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            Net::DecodedRouterPacket Sprt{};
            if (Net::DecodeRouterPacket(Buf, static_cast<size_t>(N), Sprt)) {
                HandleRouterPacket(Sprt, Src, Len);
                continue;
            }
            if (N < 30 || Buf[0] != 0xEAu || Buf[1] != 0xD0u) continue;
            const size_t OptLen = Buf[3], PayLen = Utils::ReadLe16(Buf + 4);
            const uint8_t ClientPort = Buf[6] & 0xFu, Type = Utils::ReadLe16(Buf + 8) & 0xFu;
            const uint16_t Flags = Utils::ReadLe16(Buf + 8) >> 4, Seq = Utils::ReadLe16(Buf + 12);
            if (Type == 0u) {
                SendToPeer(SignAndEncode(ClientPort, 0u, 0x001u, 0u, 0u, SynConnectOpts(0u, ServerSig), {}, {}), Src,
                           socklen_t(Len));
            } else if (Type == 1u) {
                HandleSynConnect(Buf, OptLen, ClientPort, Src, Len, Enc, Dec, ClientSig, ServerSig, ServerSeq, Rc4Key);
            } else if (Type == 2u && (Flags & 0x001u) == 0u && 30u + OptLen + PayLen <= static_cast<size_t>(N)) {
                HandleDataPacket(Buf, OptLen, PayLen, ClientPort, Seq, Src, Len, Dec, Enc, ClientSig, ServerSeq);
            }
        }
    }

    bool AllowVersion;
    Net::HostSocket Sock{Net::InvalidHostSocket};
    uint16_t BoundPort{0};
    std::array<uint8_t, 16> AccessDigest{};
    std::array<uint8_t, 4> AccessSum{};
    std::atomic<bool> Stop{false};
    std::atomic<bool> VersionChecked{false};
    std::atomic<bool> SignedUp{false};
    std::atomic<bool> RouterRegistered{false};
    std::atomic<uint32_t> SignedUpPid{0};
    mutable std::mutex PseudoMutex;
    std::string SignedUpPseudo;
    std::thread Worker;
};

struct ScopedTempDir {
    std::filesystem::path Root;
    explicit ScopedTempDir(const char* Name) : Root(std::filesystem::temp_directory_path() / Name) {
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
        std::filesystem::create_directories(Root, Ec);
    }
    ~ScopedTempDir() {
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
    }
};

} // namespace AuthTestsDetail

TEST_CASE("SplatPcServerBackend completes UDP version check, signup, and SPRT router registration",
          "[online][splatpc-server]") {
    AuthTestsDetail::ScopedTempDir Dir("splatpc_udp_auth_test");
    const auto SettingsPath = Dir.Root / "settings.ini";
    AuthTestsDetail::MockSplatRecompServer Mock(true);

    REQUIRE(Runtime::Online::UpdateSettingsFile({{"online_backend", "splatpc-server"},
                                                 {"online_prompt_on_launch", "0"},
                                                 {"online_server", "127.0.0.1:" + std::to_string(Mock.Port())},
                                                 {"pseudo", "Inkling"}},
                                                SettingsPath));

    Runtime::Online::OnlineManager::Boot(SettingsPath);
    REQUIRE(Runtime::Online::OnlineManager::IsOnline());
    auto& Backend = Runtime::Online::OnlineManager::ActiveBackend();
    REQUIRE(Backend.SupportsFriends());
    REQUIRE_FALSE(Backend.GetFriendsDirectory().empty());
    REQUIRE(Backend.ResolveHost("nncs1.app.nintendowifi.net") == AuthTestsDetail::Net::VirtualNncs1Address);

    Runtime::Online::Backends::NexAuthToken Token;
    std::string Err;
    REQUIRE(Backend.AcquireNexToken(0x10176900u, Token, Err));
    REQUIRE(Mock.SawVersionCheck());
    REQUIRE(Mock.SawSignup());
    REQUIRE(Mock.SawRouter());
    REQUIRE(Mock.RegisteredPid() == Backend.GetPrincipalId());
    REQUIRE(Mock.RegisteredPseudo() == "Inkling");
    REQUIRE(Token.Host == "127.0.0.1");
    REQUIRE(Token.Port == Mock.Port());
    REQUIRE(std::filesystem::exists(Dir.Root / "online_registered.txt"));
}

} // namespace SplatPortEngine::Tests
