#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Surface.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("GX2CalcSurfaceSizeAndAlignment handles zero-format uninitialized surfaces without aborting",
          "[runtime][gx2]") {
    using namespace Runtime;
    namespace SurfOff = Renderer::Gx2::SurfaceOffset;

    std::vector<uint8_t> Mem(0x10000u, 0u);
    std::vector<HostFunc> Table(DispatchEntries, nullptr);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.dispatch_table = Table.data();
    Cpu.dispatch_size = static_cast<uint32_t>(Table.size());
    Cpu.guest_memory_size = Mem.size();

    Cafe::Gx2Detail::RegisterSurfaceLayout(&Cpu);

    const uint32_t ZeroSurf = 0x1000u;
    Write32(Mem.data(), ZeroSurf + SurfOff::ImageSize, 0xDEADBEEFu);
    Write32(Mem.data(), ZeroSurf + SurfOff::MipmapSize, 0xCAFEBABEu);
    Write32(Mem.data(), ZeroSurf + SurfOff::MipOffsets, 0x12345678u);
    Cpu.r[3] = ZeroSurf;
    Dispatch(&Cpu, ADDR_GX2CalcSurfaceSizeAndAlignment);

    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::MipLevels) == 1u);
    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::ImageSize) == 0u);
    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::MipmapSize) == 0u);
    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::Alignment) == 1u);
    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::Pitch) == 0u);
    REQUIRE(Read32(Mem.data(), ZeroSurf + SurfOff::MipOffsets) == 0u);

    const uint32_t ValidSurf = 0x2000u;
    Write32(Mem.data(), ValidSurf + SurfOff::Dim, 1u);
    Write32(Mem.data(), ValidSurf + SurfOff::Width, 64u);
    Write32(Mem.data(), ValidSurf + SurfOff::Height, 64u);
    Write32(Mem.data(), ValidSurf + SurfOff::Depth, 1u);
    Write32(Mem.data(), ValidSurf + SurfOff::MipLevels, 1u);
    Write32(Mem.data(), ValidSurf + SurfOff::Format, 0x0000001Au);
    Cpu.r[3] = ValidSurf;
    Dispatch(&Cpu, ADDR_GX2CalcSurfaceSizeAndAlignment);

    REQUIRE(Read32(Mem.data(), ValidSurf + SurfOff::ImageSize) >= 64u * 64u * 4u);
    REQUIRE(Read32(Mem.data(), ValidSurf + SurfOff::Alignment) > 0u);
    REQUIRE(Read32(Mem.data(), ValidSurf + SurfOff::Pitch) >= 64u);
}

} // namespace SplatPortEngine::Tests
