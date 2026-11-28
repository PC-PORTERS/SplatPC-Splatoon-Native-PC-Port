#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static void OSReport(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    if (!Addr || !MemoryAccessible(Cpu->mem, Addr, 1)) return;
    const char* Fmt = reinterpret_cast<const char*>(Cpu->mem + Addr);
    size_t Length = strnlen(Fmt, static_cast<size_t>(std::min<uint64_t>(256, Cpu->guest_memory_size - Addr)));
    while (Length && Fmt[Length - 1] == '\n') --Length;
    Utils::TraceLog(Utils::LogLevel::Info, "OSReport", "%.*s [r4=%08X r5=%08X]", int(Length), Fmt, Arg(Cpu, 1),
                    Arg(Cpu, 2));
}

static void OSPanic(CPUState* Cpu) {
    const uint32_t FileAddr = Arg(Cpu, 0), Line = Arg(Cpu, 1), FmtAddr = Arg(Cpu, 2);
    const char* File = FileAddr ? reinterpret_cast<const char*>(Cpu->mem + FileAddr) : "?";
    const char* Fmt = FmtAddr ? reinterpret_cast<const char*>(Cpu->mem + FmtAddr) : "";
    (void)File;
    (void)Line;
    Utils::TraceLog(Utils::LogLevel::Fatal, "OSPanic", "%s:%d %s (r6=%08X r7=%08X r8=%08X LR=%08X SP=%08X)", File,
                    int(Line), Fmt, Cpu->r[6], Cpu->r[7], Cpu->r[8], Cpu->lr, Cpu->r[1]);
    std::exit(1);
}

static void COSWarn(CPUState* Cpu) {
    (void)Cpu;
}
static void OSVReport(CPUState* Cpu) {
    (void)Cpu;
}
static void OSConsoleWrite(CPUState* Cpu) {
    (void)Cpu;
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
