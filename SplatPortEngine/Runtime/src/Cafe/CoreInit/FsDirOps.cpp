#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <cstring>
#include <filesystem>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

void RegisterFsClient(CPUState* Cpu);

struct DirCursor {
    std::filesystem::directory_iterator It;
    std::filesystem::directory_iterator End;
    bool Active{false};
};

static constexpr int32_t FsOk = 0;
static constexpr int32_t FsEnd = -4;
static constexpr int32_t FsNotFound = -6;
static constexpr int32_t FsPermError = -14;
static constexpr int32_t FsFatalError = -128;

static DirCursor DirHandles[256]{};

static void FSOpenDir(CPUState* Cpu) {
    char Host[512]{};
    const char* GPath = GuestCString(Cpu, Arg(Cpu, 2));
    const uint32_t HandleOut = Arg(Cpu, 3);
    if (HandleOut) RequireGuestRange(Cpu, HandleOut, 4u);
    if (!RemapGuestPath(GPath, Host, sizeof(Host))) {
        Ret(Cpu) = static_cast<uint32_t>(FsPermError);
        return;
    }
    std::error_code Ec;
    if (!std::filesystem::is_directory(Host, Ec)) {
        SetFsLastError(FsNotFound);
        Ret(Cpu) = static_cast<uint32_t>(FsNotFound);
        return;
    }
    uint32_t Handle = 0;
    for (uint32_t I = 1; I < 256u; ++I) {
        if (!DirHandles[I].Active) {
            DirHandles[I].It = std::filesystem::directory_iterator(Host, Ec);
            DirHandles[I].Active = !Ec;
            if (!Ec) Handle = I;
            break;
        }
    }
    if (!Handle) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    if (HandleOut) Write32(Cpu->mem, HandleOut, Handle);
    SetFsLastError(FsOk);
    Ret(Cpu) = FsOk;
}

static void FSCloseDir(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 2);
    if (H < 256u && DirHandles[H].Active) DirHandles[H] = {};
    Ret(Cpu) = FsOk;
}

static void FSReadDir(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 2), EntryOut = Arg(Cpu, 3);
    if (H >= 256u || !DirHandles[H].Active) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    if (EntryOut) RequireGuestRange(Cpu, EntryOut, 64u + 256u);
    auto& Cursor = DirHandles[H];
    if (Cursor.It == Cursor.End) {
        SetFsLastError(FsEnd);
        Ret(Cpu) = static_cast<uint32_t>(FsEnd);
        return;
    }
    const std::string Name = Cursor.It->path().filename().string();
    std::error_code Ec;
    Cursor.It.increment(Ec);
    if (EntryOut) {
        std::memset(Cpu->mem + EntryOut, 0, 64u + 256u);
        std::strncpy(reinterpret_cast<char*>(Cpu->mem + EntryOut + 64u), Name.c_str(), 255u);
    }
    SetFsLastError(FsOk);
    Ret(Cpu) = FsOk;
}

template <void (*Fn)(CPUState*)> static void LockedFsCall(CPUState* Cpu) {
    std::lock_guard Guard(FsGlobalMutex());
    Fn(Cpu);
}

void RegisterFs(CPUState* Cpu) {
    RegisterFsClient(Cpu);
    RegisterFsFiles(Cpu);
#ifdef ADDR_FSOpenDir
    OsRegister(Cpu, ADDR_FSOpenDir, LockedFsCall<FSOpenDir>);
#endif
#ifdef ADDR_FSCloseDir
    OsRegister(Cpu, ADDR_FSCloseDir, LockedFsCall<FSCloseDir>);
#endif
#ifdef ADDR_FSReadDir
    OsRegister(Cpu, ADDR_FSReadDir, LockedFsCall<FSReadDir>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
