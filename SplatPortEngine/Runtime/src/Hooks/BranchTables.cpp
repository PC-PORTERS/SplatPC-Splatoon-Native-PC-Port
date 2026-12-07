#include "Hooks/Hooks.hpp"
#include "Core/RuntimeApi.hpp"
#include "GameBranchTables.hpp"
#include "GameRevision.hpp"
#include "VpadAddrs.hpp"

#if defined(_MSC_VER)
extern "C" void Gambit_tables_register(CPUState* Cpu);
extern "C" void Gambit_tables_register_none(CPUState*) {}
#pragma comment(linker, "/alternatename:Gambit_tables_register=Gambit_tables_register_none")
#else
extern "C" __attribute__((weak)) void Gambit_tables_register(CPUState*) {}
#endif

namespace SplatPortEngine::Runtime::Hooks {

#ifdef ADDR_VPADRead
static_assert(ADDR_VPADRead >= Manifest::Globals::PltBegin && ADDR_VPADRead < Manifest::Globals::PltEnd,
              "PLT headers mismatch manifest revision");
#endif

void InstallBranchTables(CPUState* Cpu) {
#if SPLATPORT_GAME_REVISION == 288
    Gambit_tables_register(Cpu);
    unsigned Linked = 0;
    for (unsigned Index = 0; Index < Manifest::BranchTableCount; ++Index) {
        const auto& Table = Manifest::BranchTables[Index];
        for (unsigned Slot = 0; Slot < Table.Count; ++Slot) {
            const uint32_t Target = Table.Targets[Slot];
            const uint32_t From = Table.Base + 4u * Slot;
            const uint32_t FromIdx = From >> 2;
            const uint32_t ToIdx = Target >> 2;
            if (FromIdx < Cpu->dispatch_size && ToIdx < Cpu->dispatch_size && !Cpu->dispatch_table[FromIdx] &&
                Cpu->dispatch_table[ToIdx]) {
                Cpu->dispatch_table[FromIdx] = Cpu->dispatch_table[ToIdx];
                ++Linked;
            }
        }
    }
    if (Linked == 0)
        Utils::TraceLog(Utils::LogLevel::Warning, "branch-tables", "no table slot linked");
    else
        Utils::TraceLog(Utils::LogLevel::Info, "branch-tables", "%u table slots linked", Linked);
#else
    (void)Cpu;
#endif
}

} // namespace SplatPortEngine::Runtime::Hooks
