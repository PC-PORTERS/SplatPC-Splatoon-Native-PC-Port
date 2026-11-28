#include "Hooks/Hooks.hpp"
#include "Core/RuntimeApi.hpp"
#include "GameRevision.hpp"

#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Runtime::Hooks {

#if SPLATPORT_GAME_REVISION == 288
namespace BroadcastDetail {

constexpr uint32_t BroadcastAddr = Manifest::Globals::BroadcastDispatch;
constexpr uint32_t SetCurrentAddr = Manifest::Globals::BroadcastSetCurrent;
constexpr uint32_t MaxSteps = 50000u;

static bool Accessible(CPUState* Cpu, uint32_t Addr, uint32_t Size) {
    return Addr && uint64_t(Addr) + Size <= Cpu->guest_memory_size && MemoryAccessible(Cpu->mem, Addr, Size);
}

static void BroadcastHook(CPUState* Cpu, uint32_t, HostFunc Original) {
    const uint32_t Obj = Cpu->r[3], Key = Cpu->r[4], Msg = Cpu->r[5], Caller = Cpu->lr;
    if (!Accessible(Cpu, Obj, 0x21Cu) || !Accessible(Cpu, Key, 4u) || !Accessible(Cpu, Msg, 8u) ||
        Read32(Cpu->mem, Key) > 0x1000u) {
        Original(Cpu);
        return;
    }
    const uint32_t Sp = Cpu->r[1], Lr = Cpu->lr;
    Cpu->r[1] = Sp - 0x40u;
    Write32(Cpu->mem, Cpu->r[1], Sp);
    auto SetCurrent = [&] {
        Cpu->r[3] = Obj;
        Cpu->r[4] = 0xFFFFFFFFu;
        Call(Cpu, SetCurrentAddr);
    };
    SetCurrent();

    const uint32_t Head = Obj + 0x34u + Read32(Cpu->mem, Key) * 16u;
    const uint32_t Offset = Read32(Cpu->mem, Head + 0xCu);
    uint32_t E = Read32(Cpu->mem, Head + 4u) - Offset;
    uint32_t Steps = 0;

    while (E != Head - Read32(Cpu->mem, Head + 0xCu)) {
        Write32(Cpu->mem, Obj + 0x218u, 0u);
        const uint32_t Table = Read32(Cpu->mem, Obj + 0x30u);
        const uint32_t List = Read32(Cpu->mem, Table + 4u * Read32(Cpu->mem, E + 8u));
        const uint32_t Inner = Read32(Cpu->mem, List + 8u);
        const uint32_t O2 = Read32(Cpu->mem, Inner + 0xCu);
        const uint32_t End2 = Inner - O2;
        uint32_t X = Read32(Cpu->mem, Inner + 4u) - O2;
        if (X != End2) {
            const int32_t Delta = int16_t(Read16(Cpu->mem, Msg));
            const int32_t Index = int16_t(Read16(Cpu->mem, Msg + 2u));
            const uint32_t Func = Read32(Cpu->mem, Msg + 4u);
            uint32_t N = 0;
            for (;;) {
                ++N;
                Write32(Cpu->mem, Obj + 0x218u, N);
                if (Read32(Cpu->mem, Key) == 5u || Read32(Cpu->mem, X + 0x1Cu) == 2u) {
                    const uint32_t Self = X + uint32_t(Delta);
                    uint32_t Target = Func, R5 = N - 1u;
                    if (Index >= 0) {
                        R5 = Read32(Cpu->mem, Self + uint32_t(int32_t(int16_t(Func)))) + uint32_t(Index) * 8u;
                        Target = Read32(Cpu->mem, R5 + 4u);
                    }
                    Cpu->r[3] = Self;
                    Cpu->r[4] = N;
                    Cpu->r[5] = R5;
                    Call(Cpu, Target);
                }
                if (++Steps > MaxSteps) {
                    Utils::TraceLog(Utils::LogLevel::Warning, "broadcast", "loop stopped after %u steps caller=%08X",
                                    MaxSteps, Caller);
                    Write32(Cpu->mem, Obj + 0x218u, 0xFFFFFFFFu);
                    SetCurrent();
                    Cpu->r[1] = Sp;
                    Cpu->lr = Lr;
                    return;
                }
                X = Read32(Cpu->mem, X + O2 + 4u) - O2;
                if (X == End2) break;
                N = Read32(Cpu->mem, Obj + 0x218u);
            }
        }
        if (++Steps > MaxSteps) {
            Utils::TraceLog(Utils::LogLevel::Warning, "broadcast", "outer loop stopped caller=%08X", Caller);
            break;
        }
        E = Read32(Cpu->mem, E + Offset + 4u) - Offset;
    }
    Write32(Cpu->mem, Obj + 0x218u, 0xFFFFFFFFu);
    SetCurrent();
    Cpu->r[1] = Sp;
    Cpu->lr = Lr;
}

} // namespace BroadcastDetail
#endif

void InstallBroadcastGuard() {
#if SPLATPORT_GAME_REVISION == 288
    if (const char* V = std::getenv("RBREW_BROADCAST_GUARD"); V && std::strcmp(V, "0") == 0) return;
    if (!SetGuestHook(BroadcastDetail::BroadcastAddr, &BroadcastDetail::BroadcastHook)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "broadcast", "could not register broadcast guard");
    }
#endif
}

} // namespace SplatPortEngine::Runtime::Hooks
