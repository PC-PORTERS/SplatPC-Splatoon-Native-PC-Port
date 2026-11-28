#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "MemoryLayout.hpp"

#include <array>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

namespace DynLoadErr {
inline constexpr uint32_t Ok = 0u;
inline constexpr uint32_t InvalidAcquirePtr = 0xBAD1000Eu;
inline constexpr uint32_t InvalidModuleNamePtr = 0xBAD1000Fu;
inline constexpr uint32_t InvalidModuleName = 0xBAD10010u;
inline constexpr uint32_t InvalidParam = 0xBAD10015u;
inline constexpr uint32_t InvalidHandle = 0xBAD10017u;
inline constexpr uint32_t ModuleNotFound = 0xBAD10018u;
inline constexpr uint32_t NoCodeExports = 0xBAD1001Au;
inline constexpr uint32_t NoDataExports = 0xBAD1001Bu;
inline constexpr uint32_t ExportNotFound = 0xBAD1001Cu;
} // namespace DynLoadErr

struct ExportRecord {
    uint32_t Address{0};
    HostFunc Function{nullptr};
    bool operator==(const ExportRecord&) const = default;
};

using ExportMap = std::unordered_map<std::string, ExportRecord>;

struct ModuleRecord {
    uint32_t Handle{0};
    uint32_t References{0};
    std::array<ExportMap, 2> Exports;
};

struct DynLoadOwner {
    std::mutex Mutex;
    std::unordered_map<uint8_t*, std::unordered_map<std::string, ModuleRecord>> Arenas;
    uint32_t NextHandle{1u};
};

static DynLoadOwner& GetDynLoadOwner() {
    static auto* Owner = new DynLoadOwner;
    return *Owner;
}

static bool ValidRange(const CPUState* Cpu, uint32_t Addr, uint32_t Size) {
    return Cpu && Cpu->mem && Cpu->guest_memory_size <= Common::MemoryLayout::ArenaEnd &&
           uint64_t(Addr) + Size <= Cpu->guest_memory_size && MemoryAccessible(Cpu->mem, Addr, Size);
}

static bool ValidOutput(const CPUState* Cpu, uint32_t Addr) {
    return Addr && !(Addr & 3u) && ValidRange(Cpu, Addr, 4u);
}

static bool ReadString(const CPUState* Cpu, uint32_t Addr, std::string& Out) {
    if (!Addr || !ValidRange(Cpu, Addr, 1u)) return false;
    Out.clear();
    for (uint64_t Cursor = Addr; Cursor < Cpu->guest_memory_size; ++Cursor) {
        if (!MemoryAccessible(Cpu->mem, static_cast<uint32_t>(Cursor), 1u)) return false;
        const char C = static_cast<char>(Cpu->mem[Cursor]);
        if (!C) return true;
        Out.push_back(C);
    }
    return false;
}

static HostFunc RegisteredFn(const CPUState* Cpu, uint32_t Addr) {
    if (!Cpu || !Addr || (Addr & 3u) || !Cpu->dispatch_table || (Addr >> 2) >= Cpu->dispatch_size) return nullptr;
    return Cpu->dispatch_table[Addr >> 2];
}

static uint32_t FreshHandle(DynLoadOwner& Owner) {
    if (!Owner.NextHandle || Owner.NextHandle == (std::numeric_limits<uint32_t>::max)()) {
        throw std::overflow_error("DynLoad handle space exhausted");
    }
    return Owner.NextHandle++;
}

static ModuleRecord* FindByHandle(std::unordered_map<std::string, ModuleRecord>& Modules, uint32_t Handle) {
    for (auto& [Name, Mod] : Modules) {
        if (Mod.Handle == Handle && Mod.References) return &Mod;
    }
    return nullptr;
}

} // namespace CoreInitDetail

uint32_t DynLoadRegisterModule(CPUState* Cpu, std::string_view ModuleName, std::span<const DynLoadExport> Exports) {
    if (!Cpu || !Cpu->mem || !Cpu->guest_memory_size || Cpu->guest_memory_size > Common::MemoryLayout::ArenaEnd ||
        ModuleName.empty() || ModuleName.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("DynLoad module registration requires a valid arena and name");
    }
    std::array<CoreInitDetail::ExportMap, 2> Maps;
    for (const auto& Item : Exports) {
        const auto Kind = static_cast<uint32_t>(Item.ExportKind);
        if (Kind > 1u || Item.Name.empty() || Item.Name.find('\0') != std::string_view::npos) {
            throw std::invalid_argument("Invalid DynLoad export name or kind");
        }
        CoreInitDetail::ExportRecord Record{Item.GuestAddress, nullptr};
        if (Kind == 0u) {
            Record.Function = CoreInitDetail::RegisteredFn(Cpu, Item.GuestAddress);
            if (!Record.Function) throw std::invalid_argument("DynLoad code export has no callable function");
        } else if (!Item.GuestAddress || !CoreInitDetail::ValidRange(Cpu, Item.GuestAddress, 1u)) {
            throw std::invalid_argument("DynLoad data export is outside guest memory");
        }
        if (!Maps[Kind].emplace(std::string(Item.Name), Record).second) {
            throw std::invalid_argument("Duplicate DynLoad export name and kind");
        }
    }
    auto& Owner = CoreInitDetail::GetDynLoadOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& Modules = Owner.Arenas[Cpu->mem];
    const std::string Name(ModuleName);
    if (const auto Existing = Modules.find(Name); Existing != Modules.end()) {
        if (Existing->second.Exports != Maps) throw std::invalid_argument("Conflicting DynLoad module declaration");
        if (!Existing->second.Handle) Existing->second.Handle = CoreInitDetail::FreshHandle(Owner);
        return Existing->second.Handle;
    }
    CoreInitDetail::ModuleRecord Mod;
    Mod.Handle = CoreInitDetail::FreshHandle(Owner);
    Mod.Exports = std::move(Maps);
    const uint32_t Handle = Mod.Handle;
    Modules.emplace(Name, std::move(Mod));
    return Handle;
}

void DynLoadAcquire(CPUState* Cpu) {
    if (!Cpu) return;
    const uint32_t NameAddr = Cpu->r[3], Output = Cpu->r[4];
    if (!CoreInitDetail::ValidOutput(Cpu, Output)) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidAcquirePtr;
        return;
    }
    std::string Name;
    if (!CoreInitDetail::ReadString(Cpu, NameAddr, Name)) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidModuleNamePtr;
        return;
    }
    if (Name.empty()) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidModuleName;
        return;
    }
    auto& Owner = CoreInitDetail::GetDynLoadOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto Arena = Owner.Arenas.find(Cpu->mem);
    if (Arena == Owner.Arenas.end() || !Arena->second.contains(Name)) {
        Write32(Cpu->mem, Output, 0u);
        Cpu->r[3] = CoreInitDetail::DynLoadErr::ModuleNotFound;
        return;
    }
    auto& Mod = Arena->second.at(Name);
    if (Mod.References == (std::numeric_limits<uint32_t>::max)()) {
        Cpu->r[3] = 0xBAD1002Fu;
        return;
    }
    if (!Mod.Handle) Mod.Handle = CoreInitDetail::FreshHandle(Owner);
    ++Mod.References;
    Write32(Cpu->mem, Output, Mod.Handle);
    Cpu->r[3] = CoreInitDetail::DynLoadErr::Ok;
}

void DynLoadFindExport(CPUState* Cpu) {
    if (!Cpu) return;
    const uint32_t Handle = Cpu->r[3], Kind = Cpu->r[4], NameAddr = Cpu->r[5], Output = Cpu->r[6];
    if (!CoreInitDetail::ValidOutput(Cpu, Output) || Kind > 1u) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidParam;
        return;
    }
    std::string Name;
    if (!CoreInitDetail::ReadString(Cpu, NameAddr, Name) || Name.empty()) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidParam;
        return;
    }
    auto& Owner = CoreInitDetail::GetDynLoadOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto Arena = Owner.Arenas.find(Cpu->mem);
    auto* Mod = Arena == Owner.Arenas.end() ? nullptr : CoreInitDetail::FindByHandle(Arena->second, Handle);
    if (!Mod) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidHandle;
        return;
    }
    const auto& Map = Mod->Exports[Kind];
    if (Map.empty()) {
        Cpu->r[3] = Kind ? CoreInitDetail::DynLoadErr::NoDataExports : CoreInitDetail::DynLoadErr::NoCodeExports;
        return;
    }
    const auto Entry = Map.find(Name);
    if (Entry == Map.end() ||
        (Kind == 0u && CoreInitDetail::RegisteredFn(Cpu, Entry->second.Address) != Entry->second.Function)) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::ExportNotFound;
        return;
    }
    if (Kind && !CoreInitDetail::ValidRange(Cpu, Entry->second.Address, 1u)) {
        Cpu->r[3] = CoreInitDetail::DynLoadErr::InvalidParam;
        return;
    }
    Write32(Cpu->mem, Output, Entry->second.Address);
    Cpu->r[3] = CoreInitDetail::DynLoadErr::Ok;
}

void DynLoadRelease(CPUState* Cpu) {
    if (!Cpu) return;
    auto& Owner = CoreInitDetail::GetDynLoadOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto Arena = Owner.Arenas.find(Cpu->mem);
    if (Arena == Owner.Arenas.end()) return;
    if (auto* Mod = CoreInitDetail::FindByHandle(Arena->second, Cpu->r[3])) {
        if (!--Mod->References) Mod->Handle = 0u;
    }
}

void DynLoadForgetArena(const CPUState* Cpu) {
    if (!Cpu) return;
    auto& Owner = CoreInitDetail::GetDynLoadOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.Arenas.erase(Cpu->mem);
}

} // namespace SplatPortEngine::Runtime::Cafe
