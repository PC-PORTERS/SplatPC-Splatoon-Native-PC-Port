#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "MemoryLayout.hpp"

#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

struct OverlayState {
    OverlayMapperFn Mapper{nullptr};
    void* User{nullptr};
    bool Enabled{false};
};

struct OverlayOwner {
    std::mutex Mutex;
    std::unordered_map<uint8_t*, OverlayState> States;
};

static OverlayOwner& GetOverlayOwner() {
    static auto* Owner = new OverlayOwner;
    return *Owner;
}

static void RequireArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem || !Cpu->guest_memory_size || Cpu->guest_memory_size > Common::MemoryLayout::ArenaEnd) {
        throw std::runtime_error("OverlayArena requires a valid guest arena");
    }
}

static bool ValidOutput(const CPUState* Cpu, uint32_t Address, bool OverlayMapped) {
    if (!Address) return true;
    const uint64_t End = uint64_t(Address) + 4u;
    if ((Address & 3u) || End > Cpu->guest_memory_size) return false;
    namespace MemMap = Common::MemoryLayout;
    const uint64_t InitialEnd = uint64_t(MemMap::ApplicationHeapBase) + MemMap::ApplicationHeapSize;
    return End <= InitialEnd || (OverlayMapped && Address >= MemMap::OverlayBase &&
                                 End <= uint64_t(MemMap::OverlayBase) + MemMap::OverlaySize);
}

static void PublishOverlayRange(CPUState* Cpu, uint32_t BaseOut, uint32_t SizeOut, bool Enabled) {
    namespace MemMap = Common::MemoryLayout;
    if (BaseOut) Write32(Cpu->mem, BaseOut, Enabled ? MemMap::OverlayBase : 0u);
    if (SizeOut) Write32(Cpu->mem, SizeOut, Enabled ? MemMap::OverlaySize : 0u);
}

static void OSEnableOverlayArena(CPUState* Cpu) {
    RequireArena(Cpu);
    const uint32_t BaseOut = Arg(Cpu, 1), SizeOut = Arg(Cpu, 2);
    if (!ValidOutput(Cpu, BaseOut, true) || !ValidOutput(Cpu, SizeOut, true)) {
        throw std::runtime_error("OverlayArena output is invalid");
    }
    auto& Owner = GetOverlayOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    if (!State.Enabled) {
        namespace MemMap = Common::MemoryLayout;
        if (!State.Mapper) throw std::runtime_error("OverlayArena has no host mapping backend");
        if (!State.Mapper(State.User, MemMap::OverlayBase, MemMap::OverlaySize, true)) {
            throw std::runtime_error("OverlayArena host mapping failed");
        }
        State.Enabled = true;
    }
    PublishOverlayRange(Cpu, BaseOut, SizeOut, true);
}

static void OSIsEnabledOverlayArena(CPUState* Cpu) {
    RequireArena(Cpu);
    auto& Owner = GetOverlayOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto It = Owner.States.find(Cpu->mem);
    Ret(Cpu) = (It != Owner.States.end() && It->second.Enabled) ? 1u : 0u;
}

void RegisterOverlay(CPUState* Cpu) {
    RequireArena(Cpu);
#ifdef ADDR_OSEnableOverlayArena
    OsRegister(Cpu, ADDR_OSEnableOverlayArena, OSEnableOverlayArena);
#endif
#ifdef ADDR_OSIsEnabledOverlayArena
    OsRegister(Cpu, ADDR_OSIsEnabledOverlayArena, OSIsEnabledOverlayArena);
#endif
}

} // namespace CoreInitDetail

void OverlaySetMapper(CPUState* Cpu, OverlayMapperFn Mapper, void* User) {
    CoreInitDetail::RequireArena(Cpu);
    auto& Owner = CoreInitDetail::GetOverlayOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    if (State.Enabled && (Mapper != State.Mapper || User != State.User)) {
        throw std::runtime_error("Cannot replace the backend of an enabled OverlayArena");
    }
    State.Mapper = Mapper;
    State.User = User;
}

void OverlayForgetArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;
    auto& Owner = CoreInitDetail::GetOverlayOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States.erase(Cpu->mem);
}

} // namespace SplatPortEngine::Runtime::Cafe
