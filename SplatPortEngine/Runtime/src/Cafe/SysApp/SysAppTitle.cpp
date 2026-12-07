#include "Addresses/StubsAddrs.hpp"
#include "Cafe/SysApp.hpp"
#include "Core/OsCommon.hpp"

#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {

// Full 64-bit system application title IDs per region column: Japan, USA, Europe.
static constexpr uint64_t SystemApplicationTitles[][3] = {
    {0x5001010040000ull, 0x5001010040100ull, 0x5001010040200ull}, // Wii U Menu
    {0x5001010047000ull, 0x5001010047100ull, 0x5001010047200ull}, // System Settings
    {0x5001010048000ull, 0x5001010048100ull, 0x5001010048200ull}, // Parental Controls
    {0x5001010049000ull, 0x5001010049100ull, 0x5001010049200ull}, // User Settings
    {0x500101004A000ull, 0x500101004A100ull, 0x500101004A200ull}, // Mii Maker
    {0x500101004B000ull, 0x500101004B100ull, 0x500101004B200ull}, // Account Settings
    {0x500101004C000ull, 0x500101004C100ull, 0x500101004C200ull}, // Daily Log
    {0x500101004D000ull, 0x500101004D100ull, 0x500101004D200ull}, // Notifications
    {0x500101004E000ull, 0x500101004E100ull, 0x500101004E200ull}, // Health and Safety
    {0x5001B10059000ull, 0x5001B10059100ull, 0x5001B10059200ull}, // Electronic Manual
    {0x500101005A000ull, 0x500101005A100ull, 0x500101005A200ull}, // Wii U Chat
    {0x5001010062000ull, 0x5001010062100ull, 0x5001010062200ull}, // Data Transfer
};

struct SysAppTitleOwner {
    std::mutex Mutex;
    std::unordered_map<const uint8_t*, uint32_t> ProductAreas;
};

static SysAppTitleOwner& GetSysAppTitleOwner() {
    static auto* Owner = new SysAppTitleOwner;
    return *Owner;
}

static uint32_t RequireProductArea(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) throw std::runtime_error("SysApp requires a valid guest arena");

    auto& Owner = GetSysAppTitleOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto It = Owner.ProductAreas.find(Cpu->mem);
    if (It == Owner.ProductAreas.end()) throw std::runtime_error("SysApp title product area has not been configured");

    return It->second;
}

static void SYSGetSystemApplicationTitleId(CPUState* Cpu) {
    const uint64_t TitleId = SysAppTitleId(Arg(Cpu, 0), RequireProductArea(Cpu));
    Ret(Cpu) = static_cast<uint32_t>(TitleId >> 32);
    RetLo(Cpu) = static_cast<uint32_t>(TitleId);
}

uint64_t SysAppTitleId(uint32_t Index, uint32_t ProductArea) {
    if (Index >= sizeof(SystemApplicationTitles) / sizeof(SystemApplicationTitles[0])) {
        throw std::runtime_error("System application index is outside the known table");
    }

    switch (ProductArea) {
    case 1: return SystemApplicationTitles[Index][0];
    case 2: return SystemApplicationTitles[Index][1];
    case 4: return SystemApplicationTitles[Index][2];
    default: throw std::runtime_error("System application ids are unknown for this product area");
    }
}

void SysAppConfigureTitle(CPUState* Cpu, uint32_t ProductArea) {
    if (!Cpu || !Cpu->mem) throw std::runtime_error("SysApp requires a valid guest arena");
    if (ProductArea != 1u && ProductArea != 2u && ProductArea != 4u) {
        throw std::invalid_argument("SysApp product area must be Japan (1), USA (2), or Europe (4)");
    }

    auto& Owner = GetSysAppTitleOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.ProductAreas[Cpu->mem] = ProductArea;
}

void SysAppForgetArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;

    auto& Owner = GetSysAppTitleOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.ProductAreas.erase(Cpu->mem);
}

void RegisterSysApp(CPUState* Cpu) {
#ifdef ADDR__SYSGetSystemApplicationTitleId
    OsRegister(Cpu, ADDR__SYSGetSystemApplicationTitleId, SYSGetSystemApplicationTitleId);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
