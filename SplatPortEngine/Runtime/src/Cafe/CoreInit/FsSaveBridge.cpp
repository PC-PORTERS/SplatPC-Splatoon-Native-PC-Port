#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

static constexpr int32_t SaveOk = 0;
static constexpr int32_t SaveNotFound = -6;
static constexpr int32_t SavePermError = -14;
static constexpr int32_t SaveAccessError = -16;
static constexpr int32_t SaveFatalError = -128;

static bool SaveRootForSlot(uint32_t Slot, std::filesystem::path& Root) {
    if (Slot != 1u && Slot != 0xFFu) return false;
    Root = ResolveSaveRoot();
    if (Slot == 0xFFu) Root /= "common";
    return true;
}

static bool ResolveSavePath(const CPUState* Cpu, uint32_t Slot, uint32_t Addr, std::filesystem::path& Host) {
    std::filesystem::path Root;
    if (!SaveRootForSlot(Slot, Root)) return false;
    std::string Name = GuestCString(Cpu, Addr);
    std::replace(Name.begin(), Name.end(), '\\', '/');
    while (!Name.empty() && Name.front() == '/') Name.erase(Name.begin());
    const std::filesystem::path Rel(Name);
    if (Rel.has_root_name() || Rel.is_absolute()) return false;
    for (const auto& Part : Rel) {
        if (Part == "..") return false;
    }
    std::error_code Ec;
    const auto Base = std::filesystem::weakly_canonical(Root, Ec);
    if (Ec) return false;
    Host = std::filesystem::weakly_canonical(Root / Rel, Ec);
    if (Ec) return false;
    auto B = Base.begin(), P = Host.begin();
    for (; B != Base.end(); ++B, ++P) {
        if (P == Host.end() || *P != *B) return false;
    }
    return true;
}

static bool FlushSaveFileHandle(FILE* File) {
    if (std::fflush(File) != 0) return false;
#if defined(_WIN32)
    return _commit(_fileno(File)) == 0;
#else
    return fsync(fileno(File)) == 0;
#endif
}

} // namespace CoreInitDetail

void SaveInit(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    std::error_code Ec;
    std::filesystem::create_directories(ResolveSaveRoot(), Ec);
    Ret(Cpu) = Ec ? static_cast<uint32_t>(CoreInitDetail::SaveAccessError) : 0u;
}

void SaveInitDir(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    std::filesystem::path Root;
    if (!CoreInitDetail::SaveRootForSlot(Arg(Cpu, 0), Root)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveNotFound);
        return;
    }
    std::error_code Ec;
    std::filesystem::create_directories(Root, Ec);
    Ret(Cpu) = Ec ? static_cast<uint32_t>(CoreInitDetail::SaveAccessError) : 0u;
}

void SaveOpenFile(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    const uint32_t Slot = Arg(Cpu, 2), Output = Arg(Cpu, 5);
    std::filesystem::path Root, Path;
    if (!CoreInitDetail::SaveRootForSlot(Slot, Root)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveNotFound);
        return;
    }
    if (!CoreInitDetail::ResolveSavePath(Cpu, Slot, Arg(Cpu, 3), Path)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SavePermError);
        return;
    }
    if (!Output || !CoreInitDetail::GuestRange(Cpu, Output, 4u)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveFatalError);
        return;
    }
    const std::string Mode = CoreInitDetail::GuestCString(Cpu, Arg(Cpu, 4));
    std::string Binary;
    bool Writable = false;
    for (const auto* Permitted :
         {"r", "rb", "r+", "rb+", "r+b", "w", "wb", "w+", "wb+", "w+b", "a", "ab", "a+", "ab+", "a+b"}) {
        if (Mode != Permitted) continue;
        Writable = Mode.front() != 'r' || Mode.find('+') != std::string::npos;
        Binary = Mode.front();
        Binary += 'b';
        if (Mode.find('+') != std::string::npos) Binary += '+';
        break;
    }
    if (Binary.empty()) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SavePermError);
        return;
    }
    if (Slot == 1u && ControlDefaults::ApplySaveFile(Path) == ControlDefaults::FileResult::Failed) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveAccessError);
        return;
    }
    if (Writable) {
        std::error_code Ec;
        std::filesystem::create_directories(Path.parent_path(), Ec);
        if (Ec) {
            Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveAccessError);
            return;
        }
    }
    FILE* File = std::fopen(Path.string().c_str(), Binary.c_str());
    if (!File) {
        Ret(Cpu) =
            static_cast<uint32_t>(errno == ENOENT ? CoreInitDetail::SaveNotFound : CoreInitDetail::SaveAccessError);
        return;
    }
    const uint32_t Handle = CoreInitDetail::AllocFileHandle(File, Writable, static_cast<uint8_t>(Slot), Path);
    if (!Handle) {
        std::fclose(File);
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveFatalError);
        return;
    }
    Write32(Cpu->mem, Output, Handle);
    Ret(Cpu) = CoreInitDetail::SaveOk;
}

void SaveFlushQuota(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    const uint32_t Slot = Arg(Cpu, 2);
    std::filesystem::path Root;
    if (!CoreInitDetail::SaveRootForSlot(Slot, Root)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveNotFound);
        return;
    }
    static bool FlushOk = true;
    FlushOk = true;
    CoreInitDetail::ForEachWritableSaveHandle(static_cast<uint8_t>(Slot), [](FILE* F) {
        FlushOk = CoreInitDetail::FlushSaveFileHandle(F);
        return FlushOk;
    });
    Ret(Cpu) = FlushOk ? 0u : static_cast<uint32_t>(CoreInitDetail::SaveAccessError);
}

void SaveMakeDir(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    std::filesystem::path Path;
    if (!CoreInitDetail::ResolveSavePath(Cpu, Arg(Cpu, 2), Arg(Cpu, 3), Path)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SavePermError);
        return;
    }
    std::error_code Ec;
    std::filesystem::create_directories(Path, Ec);
    Ret(Cpu) = Ec ? static_cast<uint32_t>(CoreInitDetail::SaveAccessError) : 0u;
}

void SaveRemove(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    std::filesystem::path Path;
    if (!CoreInitDetail::ResolveSavePath(Cpu, Arg(Cpu, 2), Arg(Cpu, 3), Path)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SavePermError);
        return;
    }
    std::error_code Ec;
    if (!std::filesystem::exists(Path, Ec)) {
        Ret(Cpu) = static_cast<uint32_t>(Ec ? CoreInitDetail::SaveAccessError : CoreInitDetail::SaveNotFound);
        return;
    }
    std::filesystem::remove(Path, Ec);
    Ret(Cpu) = Ec ? static_cast<uint32_t>(CoreInitDetail::SaveAccessError) : 0u;
}

void SaveGetStat(CPUState* Cpu) {
    std::lock_guard Guard(CoreInitDetail::FsGlobalMutex());
    std::filesystem::path Path;
    if (!CoreInitDetail::ResolveSavePath(Cpu, Arg(Cpu, 2), Arg(Cpu, 3), Path)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SavePermError);
        return;
    }
    std::error_code Ec;
    const auto Status = std::filesystem::status(Path, Ec);
    if (Ec || !std::filesystem::exists(Status)) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveNotFound);
        return;
    }
    const bool IsDir = std::filesystem::is_directory(Status);
    const uint64_t Size = IsDir ? 0u : std::filesystem::file_size(Path, Ec);
    if (Ec) {
        Ret(Cpu) = static_cast<uint32_t>(CoreInitDetail::SaveAccessError);
        return;
    }
    Ret(Cpu) = CoreInitDetail::WriteFsStat(Cpu, Arg(Cpu, 4), {Size, IsDir, true})
                   ? 0u
                   : static_cast<uint32_t>(CoreInitDetail::SaveFatalError);
}

} // namespace SplatPortEngine::Runtime::Cafe
