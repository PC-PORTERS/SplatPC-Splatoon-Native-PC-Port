#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Utils.hpp"

#include <algorithm>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string_view>
#include <sys/stat.h>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static constexpr int32_t FsOk = 0;
static constexpr int32_t FsNotFound = -6;
static constexpr int32_t FsPermError = -14;
static constexpr int32_t FsAccessError = -16;
static constexpr int32_t FsFatalError = -128;

static std::mutex FsMutex;
static FILE* FileHandles[256]{};
static bool FileWritable[256]{};
static uint8_t FileSaveSlot[256]{};
static std::filesystem::path FileSavePath[256]{};

std::mutex& FsGlobalMutex() {
    return FsMutex;
}

uint32_t AllocFileHandle(FILE* File, bool Writable, uint8_t SaveSlot, const std::filesystem::path& SavePath) {
    for (uint32_t I = 1; I < 256u; ++I) {
        if (!FileHandles[I]) {
            FileHandles[I] = File;
            FileWritable[I] = Writable;
            FileSaveSlot[I] = SaveSlot;
            FileSavePath[I] = SavePath;
            return I;
        }
    }
    return 0u;
}

void ForEachWritableSaveHandle(uint8_t Slot, bool (*Visitor)(FILE* File)) {
    for (uint32_t H = 1; H < 256u; ++H) {
        if (FileHandles[H] && FileWritable[H] && FileSaveSlot[H] == Slot) {
            if (!Visitor(FileHandles[H])) return;
        }
    }
}

enum class FflDbKind : uint8_t { None, Hdb, Odb };

static FflDbKind ClassifyFflDbPath(const char* GuestPath) {
    if (!GuestPath) return FflDbKind::None;
    std::string_view Path(GuestPath);
    const auto HasSuffix = [&](std::string_view Suffix) {
        return Path.size() >= Suffix.size() && Path.substr(Path.size() - Suffix.size()) == Suffix;
    };
    if (HasSuffix("/user/common/db/FFL_HDB.dat") || HasSuffix("\\user\\common\\db\\FFL_HDB.dat")) {
        return FflDbKind::Hdb;
    }
    if (HasSuffix("/user/common/db/FFL_ODB.dat") || HasSuffix("\\user\\common\\db\\FFL_ODB.dat") ||
        HasSuffix("/user/common/db/FFL_ODB_OLD.dat") || HasSuffix("\\user\\common\\db\\FFL_ODB_OLD.dat")) {
        return FflDbKind::Odb;
    }
    return FflDbKind::None;
}

static bool EnsureFflDbFile(const char* HostPath, FflDbKind Kind) {
    if (!HostPath || !*HostPath || Kind == FflDbKind::None) return false;
    std::error_code Ec;
    if (std::filesystem::is_regular_file(HostPath, Ec)) return true;
    if (Ec) return false;
    const std::filesystem::path Path(HostPath);
    std::filesystem::create_directories(Path.parent_path(), Ec);
    if (Ec) return false;
    if (std::filesystem::is_regular_file(Path, Ec)) return !Ec;
    std::vector<uint8_t> Bytes;
    if (Kind == FflDbKind::Hdb) {
        Bytes.assign(0xAC00u, 0u);
        Bytes[0] = 'F';
        Bytes[1] = 'F';
        Bytes[2] = 'H';
        Bytes[3] = 'A';
        std::fill(Bytes.begin() + 4, Bytes.begin() + 0x7D8u, 0xFFu);
        Bytes[Bytes.size() - 2u] = 0xA7u;
        Bytes[Bytes.size() - 1u] = 0x7Au;
    } else {
        Bytes.assign(0x43840u, 0u);
        Bytes[0] = 'F';
        Bytes[1] = 'F';
        Bytes[2] = 'O';
        Bytes[3] = 'C';
        Bytes[Bytes.size() - 2u] = 0x85u;
        Bytes[Bytes.size() - 1u] = 0x6Du;
    }
    FILE* Out = std::fopen(Path.string().c_str(), "wb");
    if (!Out) return false;
    const size_t Written = std::fwrite(Bytes.data(), 1u, Bytes.size(), Out);
    const bool Ok = Written == Bytes.size() && std::fclose(Out) == 0;
    if (!Ok) {
        std::error_code RemoveEc;
        std::filesystem::remove(Path, RemoveEc);
        return false;
    }
    Utils::TraceLog(Utils::LogLevel::Info, "FS", "Seeded missing Mii database: %s", Path.string().c_str());
    return true;
}

bool WriteFsStat(CPUState* Cpu, uint32_t Out, const FsStatInfo& Info) {
    if (!Out || !GuestRange(Cpu, Out, 0x64u)) return false;
    if (Info.Size > (std::numeric_limits<uint32_t>::max)()) return false;
    const uint32_t Size = Info.IsDirectory ? 0u : static_cast<uint32_t>(Info.Size);
    std::memset(Cpu->mem + Out, 0, 0x64u);
    Write32(Cpu->mem, Out, Info.IsDirectory ? 0x80000000u : 0x01000000u);
    Write32(Cpu->mem, Out + 0x04u,
            Info.IsDirectory ? (Info.Writable ? 0x777u : 0x555u) : (Info.Writable ? 0x666u : 0x444u));
    Write32(Cpu->mem, Out + 0x10u, Size);
    Write32(Cpu->mem, Out + 0x14u, Size);
    return true;
}

static void FSOpenFile(CPUState* Cpu) {
    char Host[512]{};
    const char* GPath = GuestCString(Cpu, Arg(Cpu, 2));
    const char* Mode = GuestCString(Cpu, Arg(Cpu, 3));
    const uint32_t HandleOut = Arg(Cpu, 4);
    if (HandleOut) RequireGuestRange(Cpu, HandleOut, 4u);
    if (!RemapGuestPath(GPath, Host, sizeof(Host)) || Mode[0] != 'r' || std::strchr(Mode, '+')) {
        Ret(Cpu) = static_cast<uint32_t>(FsPermError);
        return;
    }
    FILE* F = std::fopen(Host, "rb");
    if (!F && errno == ENOENT && EnsureFflDbFile(Host, ClassifyFflDbPath(GPath))) {
        F = std::fopen(Host, "rb");
    }
    if (!F) {
        // Missing FFL resource archives are optional (the game already boots without
        // FFLResMiddleLG.dat); only the Mii databases are fatal, and they are seeded above.
        const bool Optional = std::strstr(GPath, "FFLRes") != nullptr || std::strstr(GPath, "ScalableFont") != nullptr;
        Utils::TraceLog(Optional ? Utils::LogLevel::Info : Utils::LogLevel::Error, "FS",
                        "FSOpenFile failed: %s (errno=%d)", Host, errno);
        if (std::strstr(GPath, "BmpFont") != nullptr) {
            Utils::TraceLog(Utils::LogLevel::Error, "FS",
                            "Required font archive is missing or unreadable (%s); "
                            "verify Game/content is complete and matches the build region",
                            Host);
        }
        SetFsLastError(FsNotFound);
        Ret(Cpu) = static_cast<uint32_t>(FsNotFound);
        return;
    }
    std::setvbuf(F, nullptr, _IOFBF, 64u * 1024u);
    const uint32_t H = AllocFileHandle(F, false, 0u, {});
    if (!H) {
        std::fclose(F);
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    if (HandleOut) Write32(Cpu->mem, HandleOut, H);
    SetFsLastError(FsOk);
    Ret(Cpu) = FsOk;
}

static void FSCloseFile(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 2);
    if (H < 256u && FileHandles[H]) {
        const auto SavePath = (FileWritable[H] && FileSaveSlot[H] == 1u) ? FileSavePath[H] : std::filesystem::path{};
        const int Status = std::fclose(FileHandles[H]);
        FileHandles[H] = nullptr;
        FileWritable[H] = false;
        FileSaveSlot[H] = 0u;
        FileSavePath[H].clear();
        const bool Ok = Status == 0 && (SavePath.empty() || ControlDefaults::ApplySaveFile(SavePath) !=
                                                                ControlDefaults::FileResult::Failed);
        Ret(Cpu) = Ok ? static_cast<uint32_t>(FsOk) : static_cast<uint32_t>(FsAccessError);
        return;
    }
    Ret(Cpu) = FsOk;
}

static void FSReadFile(CPUState* Cpu) {
    const uint32_t Buf = Arg(Cpu, 2), Size = Arg(Cpu, 3), Count = Arg(Cpu, 4), H = Arg(Cpu, 5);
    if (H >= 256u || !FileHandles[H]) {
        Ret(Cpu) = 0u;
        return;
    }
    RequireGuestRange(Cpu, Buf, uint64_t(Size) * Count);
    const size_t Read = std::fread(Cpu->mem + Buf, Size, Count, FileHandles[H]);
    if (Read && Size) {
        const uint64_t Bytes = std::min<uint64_t>(uint64_t(Read) * Size, UINT32_MAX);
        Renderer::Gx2::NotifyGuestRegionWrite(Buf, static_cast<uint32_t>(Bytes));
    }
    Ret(Cpu) = static_cast<uint32_t>(Read);
}

static void FSReadFileWithPos(CPUState* Cpu) {
    const uint32_t Buf = Arg(Cpu, 2), Size = Arg(Cpu, 3), Count = Arg(Cpu, 4), Pos = Arg(Cpu, 5), H = Arg(Cpu, 6);
    if (H >= 256u || !FileHandles[H]) {
        Ret(Cpu) = 0u;
        return;
    }
    RequireGuestRange(Cpu, Buf, uint64_t(Size) * Count);
    std::fseek(FileHandles[H], static_cast<long>(Pos), SEEK_SET);
    const size_t Read = std::fread(Cpu->mem + Buf, Size, Count, FileHandles[H]);
    if (Read && Size) {
        const uint64_t Bytes = std::min<uint64_t>(uint64_t(Read) * Size, UINT32_MAX);
        Renderer::Gx2::NotifyGuestRegionWrite(Buf, static_cast<uint32_t>(Bytes));
    }
    Ret(Cpu) = static_cast<uint32_t>(Read);
}

static void FSWriteFile(CPUState* Cpu) {
    const uint32_t Buf = Arg(Cpu, 2), Size = Arg(Cpu, 3), Count = Arg(Cpu, 4), H = Arg(Cpu, 5);
    if (H >= 256u || !FileHandles[H]) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    if (!FileWritable[H]) {
        Ret(Cpu) = static_cast<uint32_t>(FsPermError);
        return;
    }
    RequireGuestRange(Cpu, Buf, uint64_t(Size) * Count);
    const size_t Written = std::fwrite(Cpu->mem + Buf, Size, Count, FileHandles[H]);
    Ret(Cpu) = std::ferror(FileHandles[H]) ? static_cast<uint32_t>(FsAccessError) : static_cast<uint32_t>(Written);
}

static void FSSetPosFile(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 2), Pos = Arg(Cpu, 3);
    if (H < 256u && FileHandles[H]) std::fseek(FileHandles[H], static_cast<long>(Pos), SEEK_SET);
    Ret(Cpu) = FsOk;
}

static void FSGetStatFile(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 2), StatOut = Arg(Cpu, 3);
    if (H >= 256u || !FileHandles[H]) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
#ifdef _WIN32
    struct _stat64 Info{};
    const int Res = _fstat64(_fileno(FileHandles[H]), &Info);
    const bool IsDir = (Info.st_mode & _S_IFDIR) != 0;
#else
    struct stat Info{};
    const int Res = fstat(fileno(FileHandles[H]), &Info);
    const bool IsDir = S_ISDIR(Info.st_mode);
#endif
    if (Res != 0 || Info.st_size < 0 ||
        !WriteFsStat(Cpu, StatOut, {static_cast<uint64_t>(Info.st_size), IsDir, false})) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    Ret(Cpu) = FsOk;
}

static void FSGetStat(CPUState* Cpu) {
    char Host[512]{};
    const char* GPath = GuestCString(Cpu, Arg(Cpu, 2));
    if (!RemapGuestPath(GPath, Host, sizeof(Host))) {
        Ret(Cpu) = static_cast<uint32_t>(FsPermError);
        return;
    }
    std::error_code Ec;
    auto Status = std::filesystem::status(Host, Ec);
    if ((Ec || !std::filesystem::exists(Status)) && EnsureFflDbFile(Host, ClassifyFflDbPath(GPath))) {
        Status = std::filesystem::status(Host, Ec);
    }
    if (Ec || !std::filesystem::exists(Status)) {
        SetFsLastError(FsNotFound);
        Ret(Cpu) = static_cast<uint32_t>(FsNotFound);
        return;
    }
    const bool IsDir = std::filesystem::is_directory(Status);
    const uint64_t Size = IsDir ? 0u : std::filesystem::file_size(Host, Ec);
    if (Ec || !WriteFsStat(Cpu, Arg(Cpu, 3), {Size, IsDir, false})) {
        Ret(Cpu) = static_cast<uint32_t>(FsFatalError);
        return;
    }
    SetFsLastError(FsOk);
    Ret(Cpu) = FsOk;
}

template <void (*Fn)(CPUState*)> static void LockedFsCall(CPUState* Cpu) {
    std::lock_guard Guard(FsMutex);
    Fn(Cpu);
}

void RegisterFsFiles(CPUState* Cpu) {
#ifdef ADDR_FSOpenFile
    OsRegister(Cpu, ADDR_FSOpenFile, LockedFsCall<FSOpenFile>);
#endif
#ifdef ADDR_FSCloseFile
    OsRegister(Cpu, ADDR_FSCloseFile, LockedFsCall<FSCloseFile>);
#endif
#ifdef ADDR_FSReadFile
    OsRegister(Cpu, ADDR_FSReadFile, LockedFsCall<FSReadFile>);
#endif
#ifdef ADDR_FSReadFileWithPos
    OsRegister(Cpu, ADDR_FSReadFileWithPos, LockedFsCall<FSReadFileWithPos>);
#endif
#ifdef ADDR_FSWriteFile
    OsRegister(Cpu, ADDR_FSWriteFile, LockedFsCall<FSWriteFile>);
#endif
#ifdef ADDR_FSSetPosFile
    OsRegister(Cpu, ADDR_FSSetPosFile, LockedFsCall<FSSetPosFile>);
#endif
#ifdef ADDR_FSGetStatFile
    OsRegister(Cpu, ADDR_FSGetStatFile, LockedFsCall<FSGetStatFile>);
#endif
#ifdef ADDR_FSGetStat
    OsRegister(Cpu, ADDR_FSGetStat, LockedFsCall<FSGetStat>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
