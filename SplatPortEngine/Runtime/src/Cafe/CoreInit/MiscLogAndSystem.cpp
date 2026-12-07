#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

namespace {

constexpr size_t GuestFormatCap = 1024u;
constexpr size_t GuestStringCap = 2048u;

std::string ReadGuestBytes(const CPUState* Cpu, uint32_t Addr, size_t Max) {
    std::string Out;
    if (!Cpu || !Cpu->mem || !Addr) return Out;
    for (size_t I = 0; I < Max; ++I) {
        const uint64_t At = uint64_t(Addr) + I;
        if (At >= Cpu->guest_memory_size) break;
        if (!MemoryAccessible(Cpu->mem, static_cast<uint32_t>(At), 1u)) break;
        const char C = static_cast<char>(Cpu->mem[At]);
        if (!C) break;
        Out.push_back(C);
    }
    return Out;
}

std::string ReadGuestU16Be(const CPUState* Cpu, uint32_t Addr, size_t MaxUnits = 512u) {
    std::string Out;
    if (!Cpu || !Cpu->mem || !Addr) return Out;
    for (size_t I = 0; I < MaxUnits; ++I) {
        const uint64_t At = uint64_t(Addr) + I * 2u;
        if (At + 1u >= Cpu->guest_memory_size) break;
        if (!MemoryAccessible(Cpu->mem, static_cast<uint32_t>(At), 2u)) break;
        const auto Unit = static_cast<uint16_t>((Cpu->mem[At] << 8) | Cpu->mem[At + 1u]);
        if (!Unit) break;
        if (Unit < 0x80u) {
            Out.push_back(static_cast<char>(Unit));
        } else if (Unit < 0x800u) {
            Out.push_back(static_cast<char>(0xC0u | (Unit >> 6)));
            Out.push_back(static_cast<char>(0x80u | (Unit & 0x3Fu)));
        } else {
            Out.push_back(static_cast<char>(0xE0u | (Unit >> 12)));
            Out.push_back(static_cast<char>(0x80u | ((Unit >> 6) & 0x3Fu)));
            Out.push_back(static_cast<char>(0x80u | (Unit & 0x3Fu)));
        }
    }
    return Out;
}

struct GuestVarArgs {
    const CPUState* Cpu{nullptr};
    size_t Gpr{0};
    size_t Fpr{0};
    uint32_t StackBase{0};
    size_t StackUsed{0};

    uint32_t NextWord() {
        if (Cpu && Gpr < 11u) return Cpu->r[Gpr++];
        if (Cpu && Cpu->mem && StackBase &&
            MemoryAccessible(Cpu->mem, StackBase + static_cast<uint32_t>(StackUsed * 4u), 4u)) {
            const uint32_t V = Read32(Cpu->mem, StackBase + static_cast<uint32_t>(StackUsed * 4u));
            ++StackUsed;
            return V;
        }
        return 0u;
    }

    double NextDouble() {
        double V = 0.0;
        if (Cpu && Fpr < 8u) V = Cpu->f[Fpr++];
        // PPC varargs also occupy a GPR slot for floats; keep int/float streams aligned.
        (void)NextWord();
        return V;
    }
};

std::string FormatGuest(const CPUState* Cpu, uint32_t FmtAddr, size_t FirstGpr) {
    const std::string Fmt = ReadGuestBytes(Cpu, FmtAddr, GuestFormatCap);
    if (Fmt.empty()) return {};
    GuestVarArgs Args{Cpu, FirstGpr, 1u, 0u, 0u};
    // Overflow args live in the caller's outgoing area above the current SP.
    if (Cpu) Args.StackBase = Cpu->r[1] + 8u;
    std::string Out;
    Out.reserve(Fmt.size() + 64u);
    for (size_t I = 0; I < Fmt.size(); ++I) {
        const char C = Fmt[I];
        if (C != '%' || I + 1u >= Fmt.size()) {
            Out.push_back(C);
            continue;
        }
        const size_t SpecStart = I;
        ++I;
        if (Fmt[I] == '%') {
            Out.push_back('%');
            continue;
        }
        std::string Flags;
        while (I < Fmt.size() && (Fmt[I] == '-' || Fmt[I] == '+' || Fmt[I] == ' ' || Fmt[I] == '#' || Fmt[I] == '0')) {
            Flags.push_back(Fmt[I++]);
        }
        std::string Width;
        if (I < Fmt.size() && Fmt[I] == '*') {
            Width = std::to_string(static_cast<int>(static_cast<int32_t>(Args.NextWord())));
            ++I;
        } else {
            while (I < Fmt.size() && std::isdigit(static_cast<unsigned char>(Fmt[I]))) Width.push_back(Fmt[I++]);
        }
        std::string Prec;
        bool HasPrec = false;
        if (I < Fmt.size() && Fmt[I] == '.') {
            HasPrec = true;
            ++I;
            if (I < Fmt.size() && Fmt[I] == '*') {
                const int P = static_cast<int>(static_cast<int32_t>(Args.NextWord()));
                Prec = std::to_string(P < 0 ? 0 : P);
                ++I;
            } else {
                while (I < Fmt.size() && std::isdigit(static_cast<unsigned char>(Fmt[I]))) Prec.push_back(Fmt[I++]);
            }
        }
        std::string Length;
        while (I < Fmt.size() &&
               (Fmt[I] == 'h' || Fmt[I] == 'l' || Fmt[I] == 'L' || Fmt[I] == 'z' || Fmt[I] == 't' || Fmt[I] == 'j')) {
            Length.push_back(Fmt[I++]);
            if (Length.size() == 2u) break;
        }
        if (I >= Fmt.size()) {
            Out.append(Fmt.substr(SpecStart));
            break;
        }
        const char Spec = Fmt[I];
        const bool LongLong = Length == "ll";
        const bool Long = !LongLong && Length.find('l') != std::string::npos;
        char HostFmt[64]{};
        if (Spec == 'n') {
            Out.append("[n]");
            continue;
        }
        if (Spec == 's' || Spec == 'S') {
            const uint32_t Ptr = Args.NextWord();
            std::string Text;
            if (Ptr) {
                const bool Wide = Spec == 'S' || Length == "l" || Length == "ll";
                Text = Wide ? ReadGuestU16Be(Cpu, Ptr) : ReadGuestBytes(Cpu, Ptr, GuestStringCap);
                if (Text.empty() && !MemoryAccessible(Cpu ? Cpu->mem : nullptr, Ptr, 1u)) {
                    Text = "(bad ptr " + std::to_string(Ptr) + ")";
                }
            } else {
                Text = "(null)";
            }
            if (HasPrec && !Prec.empty()) {
                const size_t Limit = static_cast<size_t>(std::stoul(Prec));
                if (Text.size() > Limit) Text.resize(Limit);
            }
            std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%ss", Flags.c_str(), Width.c_str(), "");
            char Buf[4096]{};
            std::snprintf(Buf, sizeof(Buf), HostFmt, Text.c_str());
            Out.append(Buf);
            continue;
        }
        if (Spec == 'c') {
            const uint32_t V = Args.NextWord();
            std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%sc", Flags.c_str(), Width.c_str(), "");
            char Buf[128]{};
            std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<int>(V & 0xFFu));
            Out.append(Buf);
            continue;
        }
        if (Spec == 'p') {
            const uint32_t V = Args.NextWord();
            std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%sp", Flags.c_str(), Width.c_str());
            char Buf[128]{};
            // Render guest pointers as 8-digit hex for stable logs.
            if (Width.empty() && Flags.empty()) {
                std::snprintf(Buf, sizeof(Buf), "0x%08X", V);
            } else {
                std::snprintf(Buf, sizeof(Buf), HostFmt, reinterpret_cast<const void*>(uintptr_t(V)));
            }
            Out.append(Buf);
            continue;
        }
        if (Spec == 'd' || Spec == 'i' || Spec == 'u' || Spec == 'o' || Spec == 'x' || Spec == 'X') {
            char Buf[160]{};
            if (LongLong) {
                const uint32_t Hi = Args.NextWord(), Lo = Args.NextWord();
                const uint64_t U = (uint64_t(Hi) << 32) | Lo;
                std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%s%s%c", Flags.c_str(), Width.c_str(),
                              HasPrec ? "." : "", HasPrec ? Prec.c_str() : "", Spec == 'i' ? 'd' : Spec);
                if (Spec == 'd' || Spec == 'i') {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<long long>(U));
                } else {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<unsigned long long>(U));
                }
            } else if (Long) {
                const uint32_t V = Args.NextWord();
                std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%s%s%cl", Flags.c_str(), Width.c_str(),
                              HasPrec ? "." : "", HasPrec ? Prec.c_str() : "", Spec == 'i' ? 'd' : Spec);
                if (Spec == 'd' || Spec == 'i') {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<long>(static_cast<int32_t>(V)));
                } else {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<unsigned long>(V));
                }
            } else {
                const uint32_t V = Args.NextWord();
                std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%s%s%c", Flags.c_str(), Width.c_str(),
                              HasPrec ? "." : "", HasPrec ? Prec.c_str() : "", Spec == 'i' ? 'd' : Spec);
                if (Spec == 'd' || Spec == 'i') {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<int>(V));
                } else {
                    std::snprintf(Buf, sizeof(Buf), HostFmt, static_cast<unsigned>(V));
                }
            }
            Out.append(Buf);
            continue;
        }
        if (Spec == 'f' || Spec == 'F' || Spec == 'e' || Spec == 'E' || Spec == 'g' || Spec == 'G' || Spec == 'a' ||
            Spec == 'A') {
            const double V = Args.NextDouble();
            std::snprintf(HostFmt, sizeof(HostFmt), "%%%s%s%s%s%c", Flags.c_str(), Width.c_str(), HasPrec ? "." : "",
                          HasPrec ? Prec.c_str() : "", Spec);
            char Buf[256]{};
            std::snprintf(Buf, sizeof(Buf), HostFmt, V);
            Out.append(Buf);
            continue;
        }
        Out.append(Fmt.substr(SpecStart, I - SpecStart + 1u));
    }
    if (Out.size() > 4096u) Out.resize(4096u);
    return Out;
}

std::string FormatGuestVaList(const CPUState* Cpu, uint32_t FmtAddr, uint32_t VaAddr) {
    if (!Cpu || !VaAddr) return FormatGuest(Cpu, FmtAddr, 4u);
    CPUState Copy = *Cpu;
    for (size_t I = 0; I < 7u; ++I) {
        const uint64_t At = uint64_t(VaAddr) + I * 4u;
        if (At >= Cpu->guest_memory_size || !MemoryAccessible(Cpu->mem, static_cast<uint32_t>(At), 4u)) break;
        Copy.r[4u + I] = Read32(Cpu->mem, static_cast<uint32_t>(At));
    }
    return FormatGuest(&Copy, FmtAddr, 4u);
}

void TrimTrailingNewlines(std::string& Text) {
    while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r')) Text.pop_back();
}

} // namespace

static void OSReport(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    if (!Addr) return;
    try {
        std::string Text = FormatGuest(Cpu, Addr, 4u);
        if (Text.empty()) {
            if (!MemoryAccessible(Cpu->mem, Addr, 1u)) return;
            Text = ReadGuestBytes(Cpu, Addr, 256u);
        }
        TrimTrailingNewlines(Text);
        Utils::TraceLog(Utils::LogLevel::Info, "OSReport", "%s [r4=%08X r5=%08X]", Text.c_str(), Arg(Cpu, 1),
                        Arg(Cpu, 2));
    } catch (...) {
        if (!MemoryAccessible(Cpu->mem, Addr, 1u)) return;
        const char* Fmt = reinterpret_cast<const char*>(Cpu->mem + Addr);
        const size_t Length = strnlen(Fmt, static_cast<size_t>(std::min<uint64_t>(256, Cpu->guest_memory_size - Addr)));
        Utils::TraceLog(Utils::LogLevel::Info, "OSReport", "%.*s [r4=%08X r5=%08X]", int(Length), Fmt, Arg(Cpu, 1),
                        Arg(Cpu, 2));
    }
}

static void OSPanic(CPUState* Cpu) {
    const uint32_t FileAddr = Arg(Cpu, 0), Line = Arg(Cpu, 1), FmtAddr = Arg(Cpu, 2);
    std::string File = FileAddr ? ReadGuestBytes(Cpu, FileAddr, 256u) : "?";
    if (File.empty()) File = "?";
    std::string Text;
    try {
        Text = FormatGuest(Cpu, FmtAddr, 6u);
        if (Text.empty() && FmtAddr) Text = ReadGuestBytes(Cpu, FmtAddr, GuestFormatCap);
    } catch (...) {
        if (FmtAddr && MemoryAccessible(Cpu->mem, FmtAddr, 1u)) {
            Text = reinterpret_cast<const char*>(Cpu->mem + FmtAddr);
        }
    }
    TrimTrailingNewlines(Text);
    Utils::TraceLog(Utils::LogLevel::Fatal, "OSPanic", "%s:%d %s (r6=%08X r7=%08X r8=%08X LR=%08X SP=%08X)",
                    File.c_str(), int(Line), Text.c_str(), Cpu->r[6], Cpu->r[7], Cpu->r[8], Cpu->lr, Cpu->r[1]);
    std::fflush(nullptr);
    std::_Exit(1);
}

static void COSWarn(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    if (!Addr) return;
    try {
        std::string Text = FormatGuest(Cpu, Addr, 4u);
        TrimTrailingNewlines(Text);
        Utils::TraceLog(Utils::LogLevel::Warning, "OSReport", "%s", Text.c_str());
    } catch (...) {}
}

static void OSVReport(CPUState* Cpu) {
    const uint32_t FmtAddr = Arg(Cpu, 0), VaAddr = Arg(Cpu, 1);
    if (!FmtAddr) return;
    try {
        std::string Text = FormatGuestVaList(Cpu, FmtAddr, VaAddr);
        TrimTrailingNewlines(Text);
        Utils::TraceLog(Utils::LogLevel::Info, "OSReport", "%s", Text.c_str());
    } catch (...) {}
}

static void OSConsoleWrite(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    if (!Addr) return;
    try {
        const uint32_t MaybeLen = Arg(Cpu, 1);
        std::string Text;
        if (MaybeLen && MaybeLen < 8192u && MemoryAccessible(Cpu->mem, Addr, MaybeLen)) {
            Text.assign(reinterpret_cast<const char*>(Cpu->mem + Addr), MaybeLen);
        } else {
            Text = ReadGuestBytes(Cpu, Addr, GuestStringCap);
        }
        TrimTrailingNewlines(Text);
        if (!Text.empty()) Utils::TraceLog(Utils::LogLevel::Info, "OSReport", "%s", Text.c_str());
    } catch (...) {}
}

static void OSExitThread(CPUState* Cpu) {
    CoreInitExitThread(Cpu);
}
static void ExitFn(CPUState* Cpu) {
    std::exit(static_cast<int>(Arg(Cpu, 0)));
}
static void QuickExitFn(CPUState* Cpu) {
    std::_Exit(static_cast<int>(Arg(Cpu, 0)));
}
static void OSBlockThreadsOnExit(CPUState* Cpu) {
    (void)Cpu;
}

static void OSDynLoad_Acquire(CPUState* Cpu) {
    DynLoadAcquire(Cpu);
}
static void OSDynLoad_FindExport(CPUState* Cpu) {
    DynLoadFindExport(Cpu);
}

static void ENVGetEnvironmentVariable(CPUState* Cpu) {
    if (Arg(Cpu, 1) && Arg(Cpu, 2)) Write8(Cpu->mem, Arg(Cpu, 1), 0);
    Ret(Cpu) = 0u;
}

static void OSIsDebuggerPresent(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void OSIsDebuggerInitialized(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void OSEnableHomeButtonMenu(CPUState* Cpu) {
    (void)Cpu;
}
static void OSSavesDone_ReadyToRelease(CPUState* Cpu) {
    (void)Cpu;
}
static void bspGetHardwareVersion(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}

void RegisterMiscSystem(CPUState* Cpu) {
#ifdef ADDR_OSReport
    OsRegister(Cpu, ADDR_OSReport, OSReport);
#endif
#ifdef ADDR_OSPanic
    OsRegister(Cpu, ADDR_OSPanic, OSPanic);
#endif
#ifdef ADDR_COSWarn
    OsRegister(Cpu, ADDR_COSWarn, COSWarn);
#endif
#ifdef ADDR_OSVReport
    OsRegister(Cpu, ADDR_OSVReport, OSVReport);
#endif
#ifdef ADDR_OSConsoleWrite
    OsRegister(Cpu, ADDR_OSConsoleWrite, OSConsoleWrite);
#endif
#ifdef ADDR_OSExitThread
    OsRegister(Cpu, ADDR_OSExitThread, OSExitThread);
#endif
#ifdef ADDR_exit
    OsRegister(Cpu, ADDR_exit, ExitFn);
#endif
#ifdef ADDR__Exit
    OsRegister(Cpu, ADDR__Exit, QuickExitFn);
#endif
#ifdef ADDR_OSBlockThreadsOnExit
    OsRegister(Cpu, ADDR_OSBlockThreadsOnExit, OSBlockThreadsOnExit);
#endif
#ifdef ADDR_OSDynLoad_Acquire
    OsRegister(Cpu, ADDR_OSDynLoad_Acquire, OSDynLoad_Acquire);
#endif
#ifdef ADDR_OSDynLoad_FindExport
    OsRegister(Cpu, ADDR_OSDynLoad_FindExport, OSDynLoad_FindExport);
#endif
#ifdef ADDR_ENVGetEnvironmentVariable
    OsRegister(Cpu, ADDR_ENVGetEnvironmentVariable, ENVGetEnvironmentVariable);
#endif
#ifdef ADDR_OSIsDebuggerPresent
    OsRegister(Cpu, ADDR_OSIsDebuggerPresent, OSIsDebuggerPresent);
#endif
#ifdef ADDR_OSIsDebuggerInitialized
    OsRegister(Cpu, ADDR_OSIsDebuggerInitialized, OSIsDebuggerInitialized);
#endif
#ifdef ADDR_OSEnableHomeButtonMenu
    OsRegister(Cpu, ADDR_OSEnableHomeButtonMenu, OSEnableHomeButtonMenu);
#endif
#ifdef ADDR_OSSavesDone_ReadyToRelease
    OsRegister(Cpu, ADDR_OSSavesDone_ReadyToRelease, OSSavesDone_ReadyToRelease);
#endif
#ifdef ADDR_MCP_Open
    OsRegister(Cpu, ADDR_MCP_Open, McpOpen);
#endif
#ifdef ADDR_MCP_Close
    OsRegister(Cpu, ADDR_MCP_Close, McpClose);
#endif
#ifdef ADDR_MCP_GetSysProdSettings
    OsRegister(Cpu, ADDR_MCP_GetSysProdSettings, McpGetSysProdSettings);
#endif
#ifdef ADDR_UCOpen
    OsRegister(Cpu, ADDR_UCOpen, UcOpen);
#endif
#ifdef ADDR_UCClose
    OsRegister(Cpu, ADDR_UCClose, UcClose);
#endif
#ifdef ADDR_UCReadSysConfig
    OsRegister(Cpu, ADDR_UCReadSysConfig, UcReadSysConfig);
#endif
#ifdef ADDR_bspGetHardwareVersion
    OsRegister(Cpu, ADDR_bspGetHardwareVersion, bspGetHardwareVersion);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
