#include "Addresses/StubsAddrs.hpp"
#include "Cafe/CoreInit.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace SplatPortEngine::Runtime::Cafe {

static constexpr uint32_t SaveResultOk = 0u;

static void SAVEInit(CPUState* Cpu) {
    SaveInit(Cpu);
}
static void SAVEInitSaveDir(CPUState* Cpu) {
    SaveInitDir(Cpu);
}
static void SAVEOpenFile(CPUState* Cpu) {
    SaveOpenFile(Cpu);
}
static void SAVEFlushQuota(CPUState* Cpu) {
    SaveFlushQuota(Cpu);
}
static void SAVEMakeDir(CPUState* Cpu) {
    SaveMakeDir(Cpu);
}
static void SAVERemove(CPUState* Cpu) {
    SaveRemove(Cpu);
}
static void SAVEGetStat(CPUState* Cpu) {
    SaveGetStat(Cpu);
}
static void SAVEOpenDir(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-6);
}

static void WriteSharedSavePath(CPUState* Cpu, const char* Format) {
    const uint32_t NameAddr = Arg(Cpu, 2);
    const uint32_t OutAddr = Arg(Cpu, 3);
    const uint32_t Capacity = Arg(Cpu, 4);

    std::string FileName;
    for (uint32_t At = NameAddr;; ++At) {
        if (!NameAddr || !MemoryAccessible(Cpu->mem, At, 1u)) {
            throw std::runtime_error("SAVE shared data name is outside accessible guest memory");
        }
        const uint8_t Byte = Read8(Cpu->mem, At);
        if (!Byte) break;
        if (FileName.size() >= 0x200u) throw std::runtime_error("SAVE shared data name is unterminated");
        FileName.push_back(static_cast<char>(Byte));
    }

    char Path[0x300]{};
    const int Written = std::snprintf(Path, sizeof(Path), Format, Arg(Cpu, 0), Arg(Cpu, 1), FileName.c_str());
    if (Written < 0 || static_cast<uint32_t>(Written) >= Capacity || static_cast<size_t>(Written) >= sizeof(Path)) {
        throw std::runtime_error("SAVE shared path does not fit the guest output buffer");
    }
    if (!OutAddr || !MemoryAccessible(Cpu->mem, OutAddr, static_cast<uint64_t>(Written) + 1u)) {
        throw std::runtime_error("SAVE shared path output is outside accessible guest memory");
    }

    for (int I = 0; I <= Written; ++I) {
        Write8(Cpu->mem, OutAddr + static_cast<uint32_t>(I), static_cast<uint8_t>(Path[I]));
    }
    Ret(Cpu) = SaveResultOk;
}

static void SAVEGetSharedDataTitlePath(CPUState* Cpu) {
    WriteSharedSavePath(Cpu, "/vol/storage_mlc01/sys/title/%08x/%08x/content/%s");
}

static void SAVEGetSharedSaveDataPath(CPUState* Cpu) {
    WriteSharedSavePath(Cpu, "/vol/storage_mlc01/usr/save/%08x/%08x/user/common/%s");
}

static void SAVEGetFreeSpaceSize(CPUState* Cpu) {
    Ret(Cpu) = 0u;
    RetLo(Cpu) = 0x40000000u;
}

void RegisterStubsSave(CPUState* Cpu) {
#ifdef ADDR_SAVEInit
    OsRegister(Cpu, ADDR_SAVEInit, SAVEInit);
#endif
#ifdef ADDR_SAVEInitSaveDir
    OsRegister(Cpu, ADDR_SAVEInitSaveDir, SAVEInitSaveDir);
#endif
#ifdef ADDR_SAVEGetSharedDataTitlePath
    OsRegister(Cpu, ADDR_SAVEGetSharedDataTitlePath, SAVEGetSharedDataTitlePath);
#endif
#ifdef ADDR_SAVEGetSharedSaveDataPath
    OsRegister(Cpu, ADDR_SAVEGetSharedSaveDataPath, SAVEGetSharedSaveDataPath);
#endif
#ifdef ADDR_SAVEOpenFile
    OsRegister(Cpu, ADDR_SAVEOpenFile, SAVEOpenFile);
#endif
#ifdef ADDR_SAVEFlushQuota
    OsRegister(Cpu, ADDR_SAVEFlushQuota, SAVEFlushQuota);
#endif
#ifdef ADDR_SAVEMakeDir
    OsRegister(Cpu, ADDR_SAVEMakeDir, SAVEMakeDir);
#endif
#ifdef ADDR_SAVEOpenDir
    OsRegister(Cpu, ADDR_SAVEOpenDir, SAVEOpenDir);
#endif
#ifdef ADDR_SAVEGetStat
    OsRegister(Cpu, ADDR_SAVEGetStat, SAVEGetStat);
#endif
#ifdef ADDR_SAVERemove
    OsRegister(Cpu, ADDR_SAVERemove, SAVERemove);
#endif
#ifdef ADDR_SAVEGetFreeSpaceSize
    OsRegister(Cpu, ADDR_SAVEGetFreeSpaceSize, SAVEGetFreeSpaceSize);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
