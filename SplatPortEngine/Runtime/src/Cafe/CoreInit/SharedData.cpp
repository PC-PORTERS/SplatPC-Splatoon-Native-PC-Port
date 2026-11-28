#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"
#include "MemoryLayout.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static constexpr uint32_t SharedEntrySize = 0x1Cu;
static constexpr uint32_t SharedEntries = 4u;
static constexpr uint32_t SharedDataStart = 0x70u;

static void PutBe32(uint8_t* P, uint32_t V) {
    P[0] = static_cast<uint8_t>(V >> 24);
    P[1] = static_cast<uint8_t>(V >> 16);
    P[2] = static_cast<uint8_t>(V >> 8);
    P[3] = static_cast<uint8_t>(V);
}

static uint32_t ReadBe32Raw(const uint8_t* P) {
    return (uint32_t(P[0]) << 24) | (uint32_t(P[1]) << 16) | (uint32_t(P[2]) << 8) | P[3];
}

static bool BuildSharedData(uint8_t* Area, uint32_t AreaSize, uint32_t Base,
                            const std::array<std::vector<uint8_t>, 4>& Fonts) {
    if (!Area || AreaSize < SharedDataStart) return false;
    std::memset(Area, 0, SharedEntries * SharedEntrySize);
    uint32_t Offset = SharedDataStart, Row = 0;
    for (uint32_t I = 0; I < SharedEntries; ++I) {
        if (Fonts[I].empty()) continue;
        if (uint64_t(Offset) + Fonts[I].size() > AreaSize) return false;
        std::memcpy(Area + Offset, Fonts[I].data(), Fonts[I].size());
        uint8_t* E = Area + Row++ * SharedEntrySize;
        PutBe32(E + 0x00u, 0xFFCAFE01u + I);
        PutBe32(E + 0x04u, 2u);
        PutBe32(E + 0x0Cu, Base + Offset);
        PutBe32(E + 0x10u, static_cast<uint32_t>(Fonts[I].size()));
        Offset = (Offset + static_cast<uint32_t>(Fonts[I].size()) + 63u) & ~63u;
    }
    return true;
}

static bool LookupSharedData(const uint8_t* Area, uint32_t Type, uint32_t* GuestPtr, uint32_t* Size) {
    if (!Area || Type > 3u) return false;
    for (uint32_t I = 0; I < SharedEntries; ++I) {
        const uint8_t* E = Area + I * SharedEntrySize;
        if (ReadBe32Raw(E) != 0xFFCAFE01u + Type) continue;
        *GuestPtr = ReadBe32Raw(E + 0x0Cu);
        *Size = ReadBe32Raw(E + 0x10u);
        return *Size != 0u;
    }
    return false;
}

static void LoadSharedFonts(uint8_t* Mem) {
    static const char* const Names[4] = {"CafeCn.ttf", "CafeKr.ttf", "CafeStd.ttf", "CafeTw.ttf"};
    const char* Root = std::getenv("SPLATPORT_SYSTEM_MLC_DIR");
    if (!Root || !*Root) Root = std::getenv("RBREW_SYSTEM_MLC_DIR");
    if (!Root || !*Root) Root = std::getenv("SPLATPORT_MLC_DIR");
    if (!Root || !*Root) Root = std::getenv("RBREW_MLC_DIR");
    const std::filesystem::path MlcBase = (Root && *Root) ? std::filesystem::path(Root) : (ExeDirectory() / "mlc01");

    std::array<std::vector<uint8_t>, 4> Fonts;
    for (int I = 0; I < 4; ++I) {
        const auto Path = MlcBase / "sys/title/0005001b/10042400/content" / Names[I];
        std::ifstream In(Path, std::ios::binary);
        if (!In) {
            Utils::TraceLog(Utils::LogLevel::Warning, "coreinit", "Shared font missing: %s", Path.string().c_str());
            continue;
        }
        Fonts[I].assign(std::istreambuf_iterator<char>(In), {});
    }
    namespace MemMap = Common::MemoryLayout;
    if (!BuildSharedData(Mem + MemMap::SharedDataBase, MemMap::SharedDataSize, MemMap::SharedDataBase, Fonts)) {
        Utils::TraceLog(Utils::LogLevel::Info, "coreinit", "Shared fonts do not fit the shared-data area");
    }
}

static void OSGetSharedData(CPUState* Cpu) {
    const uint32_t Type = Arg(Cpu, 0), PtrOut = Arg(Cpu, 2), SizeOut = Arg(Cpu, 3);
    if (!PtrOut || !SizeOut) {
        Ret(Cpu) = 0u;
        return;
    }
    static std::once_flag Once;
    std::call_once(Once, [&] { LoadSharedFonts(Cpu->mem); });
    uint32_t Ptr = 0, Size = 0;
    if (!LookupSharedData(Cpu->mem + Common::MemoryLayout::SharedDataBase, Type, &Ptr, &Size)) {
        Ret(Cpu) = 0u;
        return;
    }
    Write32(Cpu->mem, PtrOut, Ptr);
    Write32(Cpu->mem, SizeOut, Size);
    Ret(Cpu) = 1u;
}

void RegisterSharedData(CPUState* Cpu) {
#ifdef ADDR_OSGetSharedData
    OsRegister(Cpu, ADDR_OSGetSharedData, OSGetSharedData);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
