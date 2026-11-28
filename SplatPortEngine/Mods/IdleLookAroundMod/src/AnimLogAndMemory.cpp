#include "IdleLookAroundState.hpp"

#include <cstdarg>
#include <cstring>

namespace SplatPortEngine::Mods::IdleLookAround {

ModState& GetModState() {
    static ModState Instance;
    return Instance;
}

void WriteLogLine(const char* Format, ...) {
    ModState& State = GetModState();
    std::lock_guard Lock(State.LogMutex);

    if (!State.LogFile || State.LogLines >= MaxLogLines) return;

    ++State.LogLines;
    const double Ms = std::chrono::duration<double, std::milli>(SteadyClock::now() - State.StartTime).count();
    std::fprintf(State.LogFile, "%10.1f ", Ms);

    va_list Args;
    va_start(Args, Format);
    std::vfprintf(State.LogFile, Format, Args);
    va_end(Args);

    std::fputc('\n', State.LogFile);
    if (State.LogLines % 64u == 0u || State.LogLines == MaxLogLines) std::fflush(State.LogFile);
}

void FlushLogFile() {
    ModState& State = GetModState();
    std::lock_guard Lock(State.LogMutex);
    if (State.LogFile) std::fflush(State.LogFile);
}

uint32_t ReadGuestWord(const CPUState* Cpu, uint32_t Address) {
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !Address || !State.Host || !State.Host->memory_accessible) return 0xDEADDEADu;
    return State.Host->memory_accessible(Cpu->mem, Address, 4u) ? splatmod_read32(Cpu->mem, Address) : 0xDEADDEADu;
}

std::string ReadGuestText(const CPUState* Cpu, uint32_t Address) {
    std::string Out;
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !Address || !State.Host || !State.Host->memory_accessible) return Out;
    if (!State.Host->memory_accessible(Cpu->mem, Address, 1u)) return Out;

    for (uint32_t I = 0u; I < 64u && State.Host->memory_accessible(Cpu->mem, Address + I, 1u); ++I) {
        const char Ch = static_cast<char>(Cpu->mem[Address + I]);
        if (!Ch) return Out;
        if (Ch < 32 || Ch > 126) return {};
        Out += Ch;
    }

    return Out;
}

std::string ResolveAnimName(const CPUState* Cpu, uint32_t Index) {
    const ModState& State = GetModState();
    if (Index >= State.Addrs.AnimCount) return Index == 0xFFFFFFFFu ? "-" : "?";
    return ReadGuestText(Cpu, ReadGuestWord(Cpu, State.Addrs.AnimTable + Index * 16u));
}

std::string DumpGuestWords(const CPUState* Cpu, uint32_t Address, unsigned ByteCount) {
    std::string Out;
    char Item[16];
    for (unsigned Offset = 0u; Offset < ByteCount; Offset += 4u) {
        std::snprintf(Item, sizeof(Item), "%08X ", ReadGuestWord(Cpu, Address + Offset));
        Out += Item;
    }
    return Out;
}

std::string FormatCpuRegisters(const CPUState* Cpu) {
    char Out[400];
    std::snprintf(Out, sizeof(Out),
                  "lr=%08X r3=%08X r4=%08X r5=%08X r6=%08X r7=%08X r8=%08X f1=%g f2=%g f3=%g s4='%s' s5='%s'", Cpu->lr,
                  Cpu->r[3], Cpu->r[4], Cpu->r[5], Cpu->r[6], Cpu->r[7], Cpu->r[8], Cpu->f[1], Cpu->f[2], Cpu->f[3],
                  ReadGuestText(Cpu, Cpu->r[4]).c_str(), ReadGuestText(Cpu, Cpu->r[5]).c_str());
    return Out;
}

struct SavedRegisters {
    uint32_t R[32]{};
    uint32_t Cr[8]{};
    uint32_t Gqr[8]{};
    uint32_t Lr{0};
    uint32_t Ctr{0};
    uint32_t Xer{0};
    uint32_t Fpscr{0};
    double F[32]{};
    double Ps1[32]{};
};

struct RegisterRestoreGuard {
    CPUState* Cpu{nullptr};
    const SavedRegisters& Saved;

    ~RegisterRestoreGuard() {
        if (!Cpu) return;
        std::memcpy(Cpu->r, Saved.R, sizeof(Saved.R));
        std::memcpy(Cpu->cr, Saved.Cr, sizeof(Saved.Cr));
        std::memcpy(Cpu->f, Saved.F, sizeof(Saved.F));
        std::memcpy(Cpu->ps1, Saved.Ps1, sizeof(Saved.Ps1));
        std::memcpy(Cpu->gqr, Saved.Gqr, sizeof(Saved.Gqr));
        Cpu->lr = Saved.Lr;
        Cpu->ctr = Saved.Ctr;
        Cpu->xer = Saved.Xer;
        Cpu->fpscr = Saved.Fpscr;
    }
};

uint32_t CallGuestWithFloat(CPUState* Cpu, uint32_t Address, std::initializer_list<uint32_t> Args, double FloatArg) {
    const ModState& State = GetModState();
    if (!Cpu || !State.Host || !State.Host->call_guest) return 0u;

    SavedRegisters Saved;
    std::memcpy(Saved.R, Cpu->r, sizeof(Saved.R));
    std::memcpy(Saved.Cr, Cpu->cr, sizeof(Saved.Cr));
    std::memcpy(Saved.F, Cpu->f, sizeof(Saved.F));
    std::memcpy(Saved.Ps1, Cpu->ps1, sizeof(Saved.Ps1));
    std::memcpy(Saved.Gqr, Cpu->gqr, sizeof(Saved.Gqr));
    Saved.Lr = Cpu->lr;
    Saved.Ctr = Cpu->ctr;
    Saved.Xer = Cpu->xer;
    Saved.Fpscr = Cpu->fpscr;

    RegisterRestoreGuard Guard{Cpu, Saved};

    uint32_t ArgValues[8]{};
    uint32_t ArgCount = 0u;
    for (uint32_t Value : Args) {
        if (ArgCount < 8u) ArgValues[ArgCount++] = Value;
    }

    Cpu->f[1] = FloatArg;
    Cpu->ps1[1] = FloatArg;
    Cpu->lr = 0u; // Ensure nested calls are never mistaken for the constructor registration site.

    uint32_t Result = 0u;
    State.Host->call_guest(Cpu, Address, ArgValues, ArgCount, &Result);
    return Result;
}

} // namespace SplatPortEngine::Mods::IdleLookAround
