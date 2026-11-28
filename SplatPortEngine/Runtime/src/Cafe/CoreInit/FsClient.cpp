#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

const char* RemapGuestPath(const char* Guest, char* Out, size_t OutSize);

static std::filesystem::path MlcRoot(bool IsSystem) {
    if (IsSystem) {
        if (const char* Env = std::getenv("SPLATPORT_SYSTEM_MLC_DIR"); Env && *Env) return std::filesystem::path(Env);
        if (const char* Env = std::getenv("RBREW_SYSTEM_MLC_DIR"); Env && *Env) return std::filesystem::path(Env);
    }
    if (const char* Env = std::getenv("SPLATPORT_MLC_DIR"); Env && *Env) return std::filesystem::path(Env);
    if (const char* Env = std::getenv("RBREW_MLC_DIR"); Env && *Env) return std::filesystem::path(Env);
    return ExeDirectory() / "mlc01";
}

const char* RemapGuestPath(const char* Guest, char* Out, size_t OutSize) {
    bool IsMlc = false;
    if (std::strncmp(Guest, "/vol/content", 12) == 0 && (Guest[12] == '/' || Guest[12] == '\0')) {
        Guest += 12;
    } else if (std::strncmp(Guest, "content:", 8) == 0) {
        Guest += 8;
    } else if (std::strncmp(Guest, "/vol/storage_mlc01", 18) == 0 && (Guest[18] == '/' || Guest[18] == '\0')) {
        Guest += 18;
        IsMlc = true;
    } else if (Guest[0] == '/') {
        return nullptr;
    }
    while (*Guest == '/' || *Guest == '\\') ++Guest;
    const std::filesystem::path Relative(Guest);
    if (Relative.is_absolute() || Relative.has_root_name()) return nullptr;
    for (const auto& Part : Relative) {
        if (Part == "..") return nullptr;
    }

    std::filesystem::path Root = IsMlc ? MlcRoot(!Relative.empty() && *Relative.begin() == "sys").lexically_normal()
                                       : ResolveContentRoot().lexically_normal();
    if (Root.has_relative_path() && Root.filename().empty()) Root = Root.parent_path();
    std::string Resolved = (Root / Relative).string();

    if (!IsMlc) {
        std::error_code Ec;
        const auto ModsContent = Root.parent_path() / "mods" / "content";
        if (std::filesystem::is_directory(ModsContent, Ec)) {
            const auto Candidate = ModsContent / Relative;
            if (std::filesystem::is_regular_file(Candidate, Ec)) Resolved = Candidate.string();
        }
    }
    if (Resolved.size() >= OutSize) return nullptr;
    std::memcpy(Out, Resolved.c_str(), Resolved.size() + 1u);
    return Out;
}

static int32_t& FsLastErrorRef() {
    static int32_t Last = 0;
    return Last;
}
void SetFsLastError(int32_t Err) {
    FsLastErrorRef() = Err;
}

static void FSInit(CPUState* Cpu) {
    (void)Cpu;
    SetFsLastError(0);
    Utils::TraceLog(Utils::LogLevel::Info, "FS", "Content root: %s", ResolveContentRoot().string().c_str());
}
static void FSShutdown(CPUState* Cpu) {
    (void)Cpu;
}
static void FSAddClient(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FSDelClient(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FSInitCmdBlock(CPUState* Cpu) {
    if (Arg(Cpu, 0)) {
        RequireGuestRange(Cpu, Arg(Cpu, 0), 0xA80u);
        std::memset(Cpu->mem + Arg(Cpu, 0), 0, 0xA80u);
    }
}
static void FSSetCmdPriority(CPUState* Cpu) {
    (void)Cpu;
}
static void FSSetStateChangeNotification(CPUState* Cpu) {
    (void)Cpu;
}
static void FSGetVolumeState(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0) ? 1u : 0xBu;
}
static void FSFlushQuota(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FSGetLastError(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(FsLastErrorRef());
}
static void FSGetLastErrorCodeForViewer(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(FsLastErrorRef());
}
static void FSGetCwd(CPUState* Cpu) {
    const uint32_t Buf = Arg(Cpu, 2), Len = Arg(Cpu, 3);
    if (Buf && Len) {
        RequireGuestRange(Cpu, Buf, Len);
        std::strncpy(reinterpret_cast<char*>(Cpu->mem + Buf), "/vol/content", Len);
        Cpu->mem[Buf + Len - 1u] = '\0';
    }
    Ret(Cpu) = 0u;
}
static void FSMakeDir(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-14);
}

void RegisterFsClient(CPUState* Cpu) {
#ifdef ADDR_FSInit
    OsRegister(Cpu, ADDR_FSInit, FSInit);
#endif
#ifdef ADDR_FSShutdown
    OsRegister(Cpu, ADDR_FSShutdown, FSShutdown);
#endif
#ifdef ADDR_FSAddClient
    OsRegister(Cpu, ADDR_FSAddClient, FSAddClient);
#endif
#ifdef ADDR_FSDelClient
    OsRegister(Cpu, ADDR_FSDelClient, FSDelClient);
#endif
#ifdef ADDR_FSInitCmdBlock
    OsRegister(Cpu, ADDR_FSInitCmdBlock, FSInitCmdBlock);
#endif
#ifdef ADDR_FSSetCmdPriority
    OsRegister(Cpu, ADDR_FSSetCmdPriority, FSSetCmdPriority);
#endif
#ifdef ADDR_FSSetStateChangeNotification
    OsRegister(Cpu, ADDR_FSSetStateChangeNotification, FSSetStateChangeNotification);
#endif
#ifdef ADDR_FSGetVolumeState
    OsRegister(Cpu, ADDR_FSGetVolumeState, FSGetVolumeState);
#endif
#ifdef ADDR_FSFlushQuota
    OsRegister(Cpu, ADDR_FSFlushQuota, FSFlushQuota);
#endif
#ifdef ADDR_FSGetLastError
    OsRegister(Cpu, ADDR_FSGetLastError, FSGetLastError);
#endif
#ifdef ADDR_FSGetLastErrorCodeForViewer
    OsRegister(Cpu, ADDR_FSGetLastErrorCodeForViewer, FSGetLastErrorCodeForViewer);
#endif
#ifdef ADDR_FSGetCwd
    OsRegister(Cpu, ADDR_FSGetCwd, FSGetCwd);
#endif
#ifdef ADDR_FSMakeDir
    OsRegister(Cpu, ADDR_FSMakeDir, FSMakeDir);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
