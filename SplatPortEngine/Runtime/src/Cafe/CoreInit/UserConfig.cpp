#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "MemoryLayout.hpp"

#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

struct ArenaConfig {
    UcSystemProfile Profile{};
    std::unordered_set<uint32_t> Handles;
};

struct UcOwner {
    std::mutex Mutex;
    std::unordered_map<const uint8_t*, ArenaConfig> Arenas;
    uint32_t NextHandle{1u};
};

struct UcItem {
    uint32_t Descriptor{0};
    uint32_t Output{0};
    uint32_t Value{0};
    uint32_t Error{0};
    uint32_t Width{4};
};

static UcOwner& GetUcOwner() {
    static auto* Owner = new UcOwner;
    return *Owner;
}

static void RequireArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem || !Cpu->guest_memory_size || Cpu->guest_memory_size > Common::MemoryLayout::ArenaEnd) {
        throw std::runtime_error("UC requires a valid guest arena");
    }
}

static ArenaConfig& RequireConfig(UcOwner& Owner, const CPUState* Cpu) {
    const auto It = Owner.Arenas.find(Cpu->mem);
    if (It == Owner.Arenas.end()) throw std::runtime_error("Native UC profile is not configured");
    return It->second;
}

} // namespace CoreInitDetail

void UcConfigureProfile(CPUState* Cpu, const UcSystemProfile& Profile) {
    CoreInitDetail::RequireArena(Cpu);
    if (Profile.Language > 11u || Profile.CountryRegistration > 255u) {
        throw std::invalid_argument("Unsupported native UC language or country value");
    }
    auto& Owner = CoreInitDetail::GetUcOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto It = Owner.Arenas.find(Cpu->mem);
    if (It != Owner.Arenas.end() && !It->second.Handles.empty() && It->second.Profile != Profile) {
        throw std::runtime_error("Cannot replace a native UC profile while sessions are open");
    }
    Owner.Arenas[Cpu->mem].Profile = Profile;
}

void UcForgetArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;
    auto& Owner = CoreInitDetail::GetUcOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.Arenas.erase(Cpu->mem);
}

void UcOpen(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    auto& Owner = CoreInitDetail::GetUcOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& Config = CoreInitDetail::RequireConfig(Owner, Cpu);
    if (Owner.NextHandle > uint32_t((std::numeric_limits<int32_t>::max)())) {
        throw std::runtime_error("Native UC session namespace exhausted");
    }
    const uint32_t Handle = Owner.NextHandle++;
    Config.Handles.insert(Handle);
    Cpu->r[3] = Handle;
}

void UcClose(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    auto& Owner = CoreInitDetail::GetUcOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& Config = CoreInitDetail::RequireConfig(Owner, Cpu);
    if (!Config.Handles.contains(Cpu->r[3])) throw std::runtime_error("Invalid UC handle");
    Config.Handles.erase(Cpu->r[3]);
    Cpu->r[3] = 0u;
}

void UcReadSysConfig(CPUState* Cpu) {
    CoreInitDetail::RequireArena(Cpu);
    UcSystemProfile Profile{};
    {
        auto& Owner = CoreInitDetail::GetUcOwner();
        std::lock_guard Lock(Owner.Mutex);
        const auto& Config = CoreInitDetail::RequireConfig(Owner, Cpu);
        if (!Config.Handles.contains(Cpu->r[3])) throw std::runtime_error("Invalid UC handle");
        Profile = Config.Profile;
    }

    constexpr uint32_t ItemSize = 0x54u;
    constexpr uint32_t KeyNotFound = uint32_t(-0x200009), InvalidType = uint32_t(-0x200006),
                       InvalidParam = uint32_t(-0x200005);
    constexpr uint32_t TypeU8 = 1u, TypeU32 = 3u;
    const uint32_t Count = Cpu->r[4], Base = Cpu->r[5];
    const uint64_t Bytes = uint64_t(Count) * ItemSize;
    if (!CoreInitDetail::GuestRange(Cpu, Base, Bytes)) {
        throw std::runtime_error("UC descriptor array is outside accessible guest memory");
    }

    std::vector<CoreInitDetail::UcItem> Items;
    Items.reserve(Count);
    for (uint32_t I = 0; I < Count; ++I) {
        const uint32_t At = Base + I * ItemSize;
        std::string Name;
        for (uint32_t J = 0; J < 64u; ++J) {
            const uint8_t Byte = Read8(Cpu->mem, At + J);
            if (!Byte) break;
            Name.push_back(static_cast<char>(Byte));
        }
        if (Name.size() == 64u) throw std::runtime_error("UC key is unterminated");
        if (Read32(Cpu->mem, At + 0x40u) != 0x777u) throw std::runtime_error("Unsupported UC read access policy");

        CoreInitDetail::UcItem Item{At, Read32(Cpu->mem, At + 0x50u), 0u, 0u, 4u};
        uint32_t ExpectedType = TypeU32;
        if (Name == "cafe.language")
            Item.Value = Profile.Language;
        else if (Name == "cafe.cntry_reg")
            Item.Value = Profile.CountryRegistration;
        else if (Name == "p_acct1.net_communication_on_game" || Name == "p_acct1.network_launcher" ||
                 Name == "p_acct1.int_movie" || Name == "p_acct1.int_browser") {
            Item.Width = 1u;
            ExpectedType = TypeU8;
        } else {
            Item.Error = KeyNotFound;
        }
        if (!Item.Error && Read32(Cpu->mem, At + 0x44u) != ExpectedType) Item.Error = InvalidType;
        if (!Item.Error && (!Item.Output || Read32(Cpu->mem, At + 0x4Cu) < Item.Width)) Item.Error = InvalidParam;
        if (!Item.Error) {
            if (!CoreInitDetail::GuestRange(Cpu, Item.Output, Item.Width)) {
                throw std::runtime_error("UC output is outside accessible guest memory");
            }
            if (uint64_t(Item.Output) < uint64_t(Base) + Bytes && uint64_t(Item.Output) + Item.Width > Base) {
                throw std::runtime_error("UC output overlaps descriptor array");
            }
        }
        Items.push_back(Item);
    }

    uint32_t Result = 0;
    for (const auto& Item : Items) {
        Write32(Cpu->mem, Item.Descriptor + 0x48u, Item.Error);
        if (Item.Error)
            Result = Item.Error;
        else if (Item.Width == 1u)
            Write8(Cpu->mem, Item.Output, static_cast<uint8_t>(Item.Value));
        else
            Write32(Cpu->mem, Item.Output, Item.Value);
    }
    Cpu->r[3] = Result;
}

} // namespace SplatPortEngine::Runtime::Cafe
