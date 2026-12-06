#include "Mods/ModHookState.hpp"
#include "Core/Dispatch.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

using GuestBodyFn = void (*)(CPUState* __restrict, uint8_t* __restrict);

bool ApiCallGuest(CPUState* Cpu, uint32_t GuestAddr, const uint32_t* Args, uint32_t ArgCount, uint32_t* OutR3) {
    if (!Cpu || (GuestAddr & 3u) != 0 || ArgCount > 8u || (ArgCount > 0 && !Args)) return false;
    HostFunc DispatchFn = nullptr;
    const uint32_t Idx = GuestAddr >> 2;
    if (Cpu->dispatch_table && Idx < Cpu->dispatch_size) DispatchFn = Cpu->dispatch_table[Idx];
    void* BodyFn = DispatchFn ? nullptr : FindGuestBody(GuestAddr, nullptr);
    if (!DispatchFn && !BodyFn) return false;

    uint32_t SavedArgs[8]{};
    std::memcpy(SavedArgs, &Cpu->r[3], sizeof(SavedArgs));
    const uint32_t SavedLr = Cpu->lr;
    for (uint32_t I = 0; I < ArgCount; ++I) Cpu->r[3u + I] = Args[I];
    if (DispatchFn)
        DispatchFn(Cpu);
    else
        reinterpret_cast<GuestBodyFn>(BodyFn)(Cpu, Cpu->mem);
    if (OutR3) *OutR3 = Cpu->r[3];
    std::memcpy(&Cpu->r[3], SavedArgs, sizeof(SavedArgs));
    Cpu->lr = SavedLr;
    return true;
}

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
