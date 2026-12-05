#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Reservations.hpp"
#include "MemoryLayout.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

struct ArenaSettings {
    McpSystemProfile Profile{};
    std::unordered_set<uint32_t> Handles;
};

struct SettingsOwner {
    std::mutex Mutex;
    std::unordered_map<const uint8_t*, ArenaSettings> Arenas;
    uint32_t NextHandle{1u};
};

static SettingsOwner& GetSettingsOwner() {
    static auto* Owner = new SettingsOwner;
    return *Owner;
}

static void RequireArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem || !Cpu->guest_memory_size || Cpu->guest_memory_size > Common::MemoryLayout::ArenaEnd) {
        throw std::runtime_error("MCP system settings require a valid guest arena");
    }
}

static void RequireProfile(const McpSystemProfile& P) {
    if (!P.ProductArea || (P.ProductArea & ~McpRegionMask) || (P.ProductArea & (P.ProductArea - 1u))) {
        throw std::invalid_argument("MCP product area must select one supported region");
    }
    if (!P.GameRegion || (P.GameRegion & ~McpRegionMask)) {
        throw std::invalid_argument("MCP game region must be a nonempty supported region mask");
    }
}

static ArenaSettings& RequireSettings(SettingsOwner& Owner, const CPUState* Cpu) {
    const auto It = Owner.Arenas.find(Cpu->mem);
    if (It == Owner.Arenas.end()) throw std::runtime_error("MCP system profile has not been configured");
    return It->second;
}

static std::array<uint8_t, McpSysProdSize> SerializeProfile(const McpSystemProfile& P) {
    RequireProfile(P);
    std::array<uint8_t, McpSysProdSize> B{};
    auto PutU32 = [&](uint32_t Off, uint32_t V) {
        for (uint32_t I = 0; I < 4u; ++I) B[Off + I] = static_cast<uint8_t>(V >> (24u - 8u * I));
    };
    auto PutArr = [&](uint32_t Off, const auto& Arr) { std::copy(Arr.begin(), Arr.end(), B.begin() + Off); };
    PutU32(0x00u, P.ProductArea);
    B[0x04u] = static_cast<uint8_t>(P.EepromVersion >> 8);
    B[0x05u] = static_cast<uint8_t>(P.EepromVersion);
    PutArr(0x06u, P.Padding06);
    PutU32(0x08u, P.GameRegion);
    PutArr(0x0Cu, P.Unknown0C);
    PutArr(0x10u, P.NtscPal);
    PutArr(0x15u, P.WifiCountry);
    B[0x19u] = P.WifiCountryRevision;
    PutArr(0x1Au, P.CodeId);
    PutArr(0x22u, P.SerialId);
    PutArr(0x2Eu, P.Unknown2E);
    PutArr(0x32u, P.ModelNumber);
    PutU32(0x42u, P.Version);
    return B;
}

} // namespace CoreInitDetail

void McpConfigureProfile(CPUState* Cpu, const McpSystemProfile& Profile) {
    CoreInitDetail::RequireArena(Cpu);
    CoreInitDetail::RequireProfile(Profile);
    auto& Owner = CoreInitDetail::GetSettingsOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto It = Owner.Arenas.find(Cpu->mem);
    if (It != Owner.Arenas.end() && !It->second.Handles.empty() && It->second.Profile != Profile) {
        throw std::runtime_error("Cannot replace an MCP profile while sessions are open");
    }
    Owner.Arenas[Cpu->mem].Profile = Profile;
}

void McpOpen(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    auto& Owner = CoreInitDetail::GetSettingsOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& Settings = CoreInitDetail::RequireSettings(Owner, Cpu);
    if (Owner.NextHandle > uint32_t((std::numeric_limits<int32_t>::max)())) {
        throw std::runtime_error("Native MCP handle namespace exhausted");
    }
    const uint32_t Handle = Owner.NextHandle++;
    Settings.Handles.insert(Handle);
    Cpu->r[3] = Handle;
}

void McpClose(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    auto& Owner = CoreInitDetail::GetSettingsOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& Settings = CoreInitDetail::RequireSettings(Owner, Cpu);
    if (!Settings.Handles.contains(Cpu->r[3])) throw std::runtime_error("Invalid MCP handle");
    Settings.Handles.erase(Cpu->r[3]);
    Cpu->r[3] = 0u;
}

void McpGetSysProdSettings(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    const uint32_t Output = Cpu->r[4];
    if (!Output || uint64_t(Output) + McpSysProdSize > Cpu->guest_memory_size ||
        !MemoryAccessible(Cpu->mem, Output, McpSysProdSize)) {
        throw std::runtime_error("MCP system settings output is outside accessible guest memory");
    }
    std::array<uint8_t, McpSysProdSize> Bytes{};
    {
        auto& Owner = CoreInitDetail::GetSettingsOwner();
        std::lock_guard Lock(Owner.Mutex);
        const auto& Settings = CoreInitDetail::RequireSettings(Owner, Cpu);
        if (!Settings.Handles.contains(Cpu->r[3])) throw std::runtime_error("Invalid MCP handle");
        Bytes = CoreInitDetail::SerializeProfile(Settings.Profile);
    }
    WriteMemory(Cpu->mem, Output, Bytes.data(), static_cast<uint32_t>(Bytes.size()));
    Cpu->r[3] = 0u;
}

void McpForgetArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;
    auto& Owner = CoreInitDetail::GetSettingsOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.Arenas.erase(Cpu->mem);
}

} // namespace SplatPortEngine::Runtime::Cafe
