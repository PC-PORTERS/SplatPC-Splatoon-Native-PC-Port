#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/OsCommon.hpp"

namespace SplatPortEngine::Runtime::Cafe {

static void ProcUIInit(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIInitEx(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIShutdown(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIProcessMessages(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ProcUISubProcessMessages(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ProcUISetMEM1Storage(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUISetBucketStorage(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIInForeground(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void ProcUIIsRunning(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void ProcUIRegisterCallback(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIRegisterCallbackCore(CPUState* Cpu) {
    (void)Cpu;
}
static void ProcUIClearCallbacks(CPUState* Cpu) {
    (void)Cpu;
}

void RegisterStubsProcUi(CPUState* Cpu) {
#ifdef ADDR_ProcUIInit
    OsRegister(Cpu, ADDR_ProcUIInit, ProcUIInit);
#endif
#ifdef ADDR_ProcUIInitEx
    OsRegister(Cpu, ADDR_ProcUIInitEx, ProcUIInitEx);
#endif
#ifdef ADDR_ProcUIShutdown
    OsRegister(Cpu, ADDR_ProcUIShutdown, ProcUIShutdown);
#endif
#ifdef ADDR_ProcUIProcessMessages
    OsRegister(Cpu, ADDR_ProcUIProcessMessages, ProcUIProcessMessages);
#endif
#ifdef ADDR_ProcUISubProcessMessages
    OsRegister(Cpu, ADDR_ProcUISubProcessMessages, ProcUISubProcessMessages);
#endif
#ifdef ADDR_ProcUISetMEM1Storage
    OsRegister(Cpu, ADDR_ProcUISetMEM1Storage, ProcUISetMEM1Storage);
#endif
#ifdef ADDR_ProcUISetBucketStorage
    OsRegister(Cpu, ADDR_ProcUISetBucketStorage, ProcUISetBucketStorage);
#endif
#ifdef ADDR_ProcUIInForeground
    OsRegister(Cpu, ADDR_ProcUIInForeground, ProcUIInForeground);
#endif
#ifdef ADDR_ProcUIIsRunning
    OsRegister(Cpu, ADDR_ProcUIIsRunning, ProcUIIsRunning);
#endif
#ifdef ADDR_ProcUIRegisterCallback
    OsRegister(Cpu, ADDR_ProcUIRegisterCallback, ProcUIRegisterCallback);
#endif
#ifdef ADDR_ProcUIRegisterCallbackCore
    OsRegister(Cpu, ADDR_ProcUIRegisterCallbackCore, ProcUIRegisterCallbackCore);
#endif
#ifdef ADDR_ProcUIClearCallbacks
    OsRegister(Cpu, ADDR_ProcUIClearCallbacks, ProcUIClearCallbacks);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
