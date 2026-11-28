#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/PpcMath.hpp"
#include "Core/Reservations.hpp"
#include "Core/Settings.hpp"
#include "Mods/ModLoader.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Tests {

static void TestBaseGuestFn(CPUState* Cpu) {
    if (Cpu) Cpu->r[3] += 10u;
}

TEST_CASE("Runtime big-endian memory access and reservations", "[runtime][memory]") {
    using namespace Runtime;
    std::vector<uint8_t> Mem(0x10000u, 0u);
    Write32(Mem.data(), 0x100u, 0xCAFEBABEu);
    Write16(Mem.data(), 0x104u, 0x1234u);
    WriteF32(Mem.data(), 0x108u, 3.5);
    REQUIRE(Read32(Mem.data(), 0x100u) == 0xCAFEBABEu);
    REQUIRE(Read16(Mem.data(), 0x104u) == 0x1234u);
    REQUIRE(ReadF32(Mem.data(), 0x108u) == 3.5);

    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.guest_memory_size = static_cast<uint32_t>(Mem.size());
    Write32(Mem.data(), 0x200u, 42u);
    REQUIRE(Lwarx(&Cpu, 0x200u) == 42u);
    Stwcx(&Cpu, 0x200u, 99u);
    REQUIRE((Cpu.cr[0] & 2u) != 0u);
    REQUIRE(Read32(Mem.data(), 0x200u) == 99u);
}

TEST_CASE("Runtime PPC math and settings normalization", "[runtime][math][settings]") {
    REQUIRE(Runtime::DivW(0x80000000u, 0xFFFFFFFFu) == 0xFFFFFFFFu);
    REQUIRE(Runtime::Clz32(0u) == 32u);
    REQUIRE(Runtime::PopCount32(0xF0F00F0Fu) == 16u);
    REQUIRE(Runtime::Rlwinm(0x12345678u, 8u, 24u, 31u) == 0x12u);

    Runtime::Settings::Values V;
    V.FrameRate = 75;
    V.CameraFov = 5;
    V.Volume = 999;
    Runtime::Settings::Normalize(V);
    REQUIRE(V.FrameRate == 60);
    REQUIRE(V.CameraFov == 40);
    REQUIRE(V.Volume == 100);
}

TEST_CASE("Cafe Mii CRC16, Nfp dump parser, and ModLoader guest hooks", "[runtime][cafe][mods]") {
    const auto Mii = Runtime::Cafe::ActDefaultMii(u"Inkling");
    REQUIRE(Runtime::Cafe::FflCrc16(Mii.data(), Mii.size()) == 0u);

    std::vector<uint8_t> BadDump(16u, 0u);
    Runtime::Cafe::NfpTag Tag;
    std::string Err;
    REQUIRE_FALSE(Runtime::Cafe::NfpParseDump(BadDump, u"Test", Tag, Err));
    REQUIRE_FALSE(Err.empty());

    std::vector<uint8_t> Mem(0x20000u, 0u);
    std::vector<HostFunc> Table(Runtime::DispatchEntries, nullptr);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.dispatch_table = Table.data();
    Cpu.dispatch_size = static_cast<uint32_t>(Table.size());
    Cpu.guest_memory_size = Mem.size();

    Runtime::RegisterFunc(&Cpu, 0x02000100u, &TestBaseGuestFn);
    Runtime::Mods::SetDispatchCpuForTest(&Cpu);
    REQUIRE(Runtime::Mods::LoadModFromPath(SPLATPORT_TEST_MOD_PATH, 288u));
    REQUIRE(Runtime::Mods::HasMods());

    Cpu.r[3] = 5u;
    Runtime::Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 22u); // +10 from TestBaseGuestFn, +7 from TestMod hook

    Runtime::Mods::UnloadModsForTest();
    Cpu.r[3] = 5u;
    Runtime::Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 15u);
}

} // namespace SplatPortEngine::Tests
