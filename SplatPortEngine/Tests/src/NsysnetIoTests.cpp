#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/MemoryArena.hpp"
#include "Online/Backends/OnlineBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "SplatModApi.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <utility>
#include <vector>

namespace SplatPortEngine::Tests {

namespace NsysnetIoTestsDetail {

struct RecordedDatagram {
    Runtime::Online::Backends::SocketEndpoint Dest{};
    std::vector<uint8_t> Payload;
};

class MultiSendMockBackend final : public Runtime::Online::Backends::OnlineBackend {
public:
    static inline std::vector<RecordedDatagram> SentCalls;
    static inline uint32_t FailAddressHost = 0u;
    static inline uint32_t FailErr = Runtime::Online::Backends::SocketErr::Blocked;

    static Runtime::Online::Backends::BackendDescriptor Descriptor() {
        return {"multi_mock", "Multi Mock", "Captures SendTo destinations for sendto_multi tests."};
    }

    Runtime::Online::Backends::BackendDescriptor Describe() const override { return Descriptor(); }
    bool IsOnline() const override { return true; }
    void Boot(const std::filesystem::path&) override {}
    void Shutdown() override {}
    uint32_t GetPrincipalId() const override { return 0x11223344u; }
    std::string GetAccountId() const override { return "multi_mock"; }
    std::string GetMiiNameUtf8() const override { return "Mock"; }
    bool AcquireNexToken(uint32_t, Runtime::Online::Backends::NexAuthToken&, std::string&) override { return false; }
    void LoadConfig(const std::filesystem::path&) override {}
    bool SaveConfig(const std::filesystem::path&) override { return true; }
    int DrawConfigUi(const SplatModUi*, bool) override { return SPLATMOD_MENU_STAY; }

    int Socket(int, int, int, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Close(uint32_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Bind(uint32_t, const Runtime::Online::Backends::SocketEndpoint&, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Connect(uint32_t, const Runtime::Online::Backends::SocketEndpoint&, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int ShutdownSocket(uint32_t, int, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int GetSockName(uint32_t, Runtime::Online::Backends::SocketEndpoint&, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int SetSockOpt(uint32_t, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Select(int, uint32_t&, uint32_t&, uint32_t&, int64_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Send(uint32_t, const uint8_t*, size_t L, uint32_t, uint32_t& E) override {
        E = 0u;
        return static_cast<int>(L);
    }
    int Recv(uint32_t, uint8_t*, size_t, uint32_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int SendTo(uint32_t, const uint8_t* D, size_t L, uint32_t, const Runtime::Online::Backends::SocketEndpoint& Dest,
               uint32_t& E) override {
        SentCalls.push_back({Dest, std::vector<uint8_t>(D, D + L)});
        if (FailAddressHost && Dest.AddressHost == FailAddressHost) {
            E = FailErr;
            return -1;
        }
        E = 0u;
        return static_cast<int>(L);
    }
    int RecvFrom(uint32_t, uint8_t*, size_t, uint32_t, Runtime::Online::Backends::SocketEndpoint*,
                 uint32_t& E) override {
        E = 0u;
        return 0;
    }
    bool AllowPeer(uint32_t) override { return true; }
    std::optional<uint32_t> ResolveHost(const std::string&) const override { return std::nullopt; }
    uint32_t AssignedAddress() const override { return 0x0A000002u; }
    uint32_t AssignedSubnet() const override { return 0xFFFFFF00u; }
};

struct ScopedSendToMultiTestEnv {
    std::filesystem::path TempDir;
    std::vector<uint8_t> Mem;
    HostFunc* DispatchTable{nullptr};
    CPUState Cpu{};

    explicit ScopedSendToMultiTestEnv(const char* Name) : Mem(0x10000u, 0u) {
        TempDir = std::filesystem::temp_directory_path() / Name;
        std::error_code Ec;
        std::filesystem::remove_all(TempDir, Ec);
        std::filesystem::create_directories(TempDir, Ec);

        MultiSendMockBackend::SentCalls.clear();
        MultiSendMockBackend::FailAddressHost = 0u;
        MultiSendMockBackend::FailErr = Runtime::Online::Backends::SocketErr::Blocked;

        Runtime::Online::OnlineManager::ResetForTests();
        auto& Registry = Runtime::Online::OnlineBackendRegistry::Instance();
        Registry.ClearForTests();
        Registry.Register<MultiSendMockBackend>();
        const auto SettingsPath = TempDir / "settings.ini";
        Runtime::Online::UpdateSettingsFile({{"online_backend", "multi_mock"}}, SettingsPath);
        Runtime::Online::OnlineManager::Boot(SettingsPath);

        DispatchTable = Runtime::AllocateDispatchTable(Runtime::DispatchEntries);
        Cpu.mem = Mem.data();
        Cpu.guest_memory_size = static_cast<uint32_t>(Mem.size());
        Cpu.dispatch_table = DispatchTable;
        Cpu.dispatch_size = Runtime::DispatchEntries;
        Runtime::Cafe::NsysnetDetail::RegisterIo(&Cpu);
    }

    ~ScopedSendToMultiTestEnv() {
        Runtime::FreeDispatchTable(DispatchTable, Runtime::DispatchEntries);
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
        std::error_code Ec;
        std::filesystem::remove_all(TempDir, Ec);
    }

    int CallSendToMulti(uint32_t Fd, uint32_t BufPtr, uint32_t Len, uint32_t AddrsPtr, uint32_t Count) {
        Cpu.r[3] = Fd;
        Cpu.r[4] = BufPtr;
        Cpu.r[5] = Len;
        Cpu.r[6] = 0u;
        Cpu.r[7] = AddrsPtr;
        Cpu.r[8] = Count;
        Runtime::Dispatch(&Cpu, ADDR_sendto_multi);
        return static_cast<int32_t>(Cpu.r[3]);
    }
};

void WriteGuestSockaddrIn(std::vector<uint8_t>& Mem, uint32_t Ptr, uint16_t Family, uint32_t IpHost,
                          uint16_t PortHost) {
    std::memset(Mem.data() + Ptr, 0, 16u);
    Runtime::Write16(Mem.data(), Ptr, Family);
    Runtime::Write16(Mem.data(), Ptr + 2u, PortHost);
    Runtime::Write32(Mem.data(), Ptr + 4u, IpHost);
}

} // namespace NsysnetIoTestsDetail

TEST_CASE("sendto_multi forwards datagrams to every destination and handles partial failures",
          "[online][nsysnet][sendto-multi]") {
    using namespace NsysnetIoTestsDetail;
    namespace SocketErr = Runtime::Online::Backends::SocketErr;

    ScopedSendToMultiTestEnv Env("splatport_sendto_multi_test");
    constexpr uint32_t BufPtr = 0x1000u;
    constexpr uint32_t AddrsPtr = 0x2000u;
    const uint8_t Payload[6] = {0x32u, 0xABu, 0x98u, 0x64u, 0x11u, 0x22u};
    std::memcpy(Env.Mem.data() + BufPtr, Payload, sizeof(Payload));

    SECTION("Broadcasts to all destinations and returns payload length") {
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 0u, AF_INET, 0x0A000001u, 10101u);
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 16u, AF_INET, 0x0A000002u, 10102u);
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 32u, AF_INET, 0x0A000003u, 10103u);

        REQUIRE(Env.CallSendToMulti(0u, BufPtr, sizeof(Payload), AddrsPtr, 3u) == int(sizeof(Payload)));
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Ok);
        REQUIRE(MultiSendMockBackend::SentCalls.size() == 3u);
        REQUIRE(MultiSendMockBackend::SentCalls[0].Dest.AddressHost == 0x0A000001u);
        REQUIRE(MultiSendMockBackend::SentCalls[0].Dest.PortHost == 10101u);
        REQUIRE(MultiSendMockBackend::SentCalls[1].Dest.AddressHost == 0x0A000002u);
        REQUIRE(MultiSendMockBackend::SentCalls[2].Dest.AddressHost == 0x0A000003u);
        REQUIRE(MultiSendMockBackend::SentCalls[2].Payload == std::vector<uint8_t>(Payload, Payload + sizeof(Payload)));
    }

    SECTION("Partial failure continues sending remaining destinations and returns length once one succeeds") {
        MultiSendMockBackend::FailAddressHost = 0x0A000001u;
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 0u, AF_INET, 0x0A000001u, 10101u);
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 16u, AF_UNIX, 0x0A000009u, 10109u);
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 32u, AF_INET, 0x0A000002u, 10102u);

        REQUIRE(Env.CallSendToMulti(0u, BufPtr, sizeof(Payload), AddrsPtr, 3u) == int(sizeof(Payload)));
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Ok);
        REQUIRE(MultiSendMockBackend::SentCalls.size() == 2u);
        REQUIRE(MultiSendMockBackend::SentCalls[0].Dest.AddressHost == 0x0A000001u);
        REQUIRE(MultiSendMockBackend::SentCalls[1].Dest.AddressHost == 0x0A000002u);
    }

    SECTION("All failed destinations report last socket error") {
        MultiSendMockBackend::FailAddressHost = 0x0A000001u;
        MultiSendMockBackend::FailErr = SocketErr::Blocked;
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 0u, AF_INET, 0x0A000001u, 10101u);
        WriteGuestSockaddrIn(Env.Mem, AddrsPtr + 16u, AF_INET, 0x0A000001u, 10102u);

        REQUIRE(Env.CallSendToMulti(0u, BufPtr, sizeof(Payload), AddrsPtr, 2u) == -1);
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Blocked);
    }

    SECTION("Rejects invalid destination counts and unmapped buffers") {
        REQUIRE(Env.CallSendToMulti(0u, BufPtr, sizeof(Payload), AddrsPtr, 0u) == -1);
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Invalid);

        REQUIRE(Env.CallSendToMulti(0u, BufPtr, sizeof(Payload), AddrsPtr, 33u) == -1);
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Invalid);

        REQUIRE(Env.CallSendToMulti(0u, 0u, sizeof(Payload), AddrsPtr, 1u) == -1);
        REQUIRE(Runtime::Cafe::NsysnetDetail::GetGuestSocketError() == SocketErr::Fault);
    }
}

} // namespace SplatPortEngine::Tests
