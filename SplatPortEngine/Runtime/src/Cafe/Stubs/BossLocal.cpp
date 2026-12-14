#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {

static std::mutex BossLock;
static std::unordered_map<uint32_t, std::string> BossStorages;
static std::unordered_map<uint32_t, std::filesystem::path> BossDataFiles;

static bool GuestRange(const CPUState* Cpu, uint64_t Address, uint64_t Size) {
    return Address && Address + Size <= Cpu->guest_memory_size &&
           MemoryAccessible(Cpu->mem, static_cast<uint32_t>(Address), Size);
}

static std::string GuestString(const CPUState* Cpu, uint32_t Address, size_t MaxLength) {
    std::string Out;
    while (Address && Out.size() < MaxLength && GuestRange(Cpu, Address, 1u) && Cpu->mem[Address]) {
        Out += static_cast<char>(Cpu->mem[Address++]);
    }
    return Address && GuestRange(Cpu, Address, 1u) && !Cpu->mem[Address] ? Out : std::string();
}

static bool IsPlainName(const std::string& Name) {
    return !Name.empty() && Name.size() < 32u && Name != "." && Name != ".." &&
           std::all_of(
               Name.begin(), Name.end(),
               [](char Ch) { return std::isalnum(static_cast<uint8_t>(Ch)) || Ch == '_' || Ch == '-' || Ch == '.'; });
}

static std::filesystem::path BossStorageDir(const std::string& Task) {
    const std::filesystem::path BackendDir = Online::OnlineManager::ActiveBackend().GetBossDirectory();
    if (!BackendDir.empty()) return BackendDir / Task;

    const std::string DirEnv = Utils::GetEnv("SPLATPORT_BOSS_DIR");
    const std::filesystem::path Root =
        !DirEnv.empty() ? std::filesystem::path(DirEnv) : (Online::SettingsFilePath().parent_path() / "boss");
    return Root / Task;
}

static bool IsBossEnabled() {
    const auto& Backend = Online::OnlineManager::ActiveBackend();
    return Backend.IsOnline() && Backend.SupportsBoss();
}

static std::vector<std::string> ListBossDataNames(const std::string& Task) {
    std::vector<std::string> Names;
    std::error_code Ec;
    std::filesystem::directory_iterator It(BossStorageDir(Task), Ec);
    std::filesystem::directory_iterator End;
    if (Ec) return {};

    while (It != End) {
        const bool IsRegular = It->is_regular_file(Ec);
        if (Ec) return {};
        if (IsRegular) {
            const auto Native = It->path().filename().native();
            if (std::all_of(Native.begin(), Native.end(), [](auto C) { return uint32_t(C) < 128u; })) {
                const std::string Name(Native.begin(), Native.end());
                if (IsPlainName(Name)) Names.push_back(Name);
            }
        }
        It.increment(Ec);
        if (Ec) return {};
    }
    std::sort(Names.begin(), Names.end());
    return Names;
}

static std::filesystem::path LookupBossDataFile(uint32_t Self) {
    std::lock_guard Lock(BossLock);
    const auto It = BossDataFiles.find(Self);
    return It == BossDataFiles.end() ? std::filesystem::path() : It->second;
}

static void StorageInitialize(CPUState* Cpu) {
    const std::string Task = GuestString(Cpu, Arg(Cpu, 1), 31u);
    std::lock_guard Lock(BossLock);
    if (IsPlainName(Task))
        BossStorages[Arg(Cpu, 0)] = Task;
    else
        BossStorages.erase(Arg(Cpu, 0));
    Ret(Cpu) = 0u;
}

static void StorageExist(CPUState* Cpu) {
    std::string Task;
    {
        std::lock_guard Lock(BossLock);
        const auto It = BossStorages.find(Arg(Cpu, 0));
        if (It != BossStorages.end()) Task = It->second;
    }
    std::error_code Ec;
    const bool Exists = IsBossEnabled() && !Task.empty() && std::filesystem::is_directory(BossStorageDir(Task), Ec);
    Ret(Cpu) = Exists ? 1u : 0u;
    Utils::TraceLog(Utils::LogLevel::Debug, "boss", "storage %s %s", Task.c_str(), Exists ? "present" : "absent");
}

static void StorageGetDataList(CPUState* Cpu) {
    const uint32_t NamesOut = Arg(Cpu, 1);
    const uint32_t MaxCount = Arg(Cpu, 2);
    const uint32_t CountOut = Arg(Cpu, 3);
    const uint32_t Offset = Arg(Cpu, 4);

    std::string Task;
    {
        std::lock_guard Lock(BossLock);
        const auto It = BossStorages.find(Arg(Cpu, 0));
        if (It != BossStorages.end()) Task = It->second;
    }

    uint32_t Written = 0u;
    if (IsBossEnabled() && !Task.empty()) {
        const auto List = ListBossDataNames(Task);
        for (size_t I = Offset; I < List.size() && Written < MaxCount; ++I, ++Written) {
            const uint64_t Slot = uint64_t(NamesOut) + uint64_t(Written) * 32u;
            if (!GuestRange(Cpu, Slot, 32u)) break;
            std::memset(Cpu->mem + Slot, 0, 32u);
            std::memcpy(Cpu->mem + Slot, List[I].data(), List[I].size());
            Utils::TraceLog(Utils::LogLevel::Debug, "boss", "data %s/%s", Task.c_str(), List[I].c_str());
        }
    }
    if (CountOut && GuestRange(Cpu, CountOut, 4u)) Write32(Cpu->mem, CountOut, Written);
    Ret(Cpu) = 0u;
}

static void NsDataInitialize(CPUState* Cpu) {
    const std::string Name = GuestString(Cpu, Arg(Cpu, 2), 31u);
    if (Arg(Cpu, 0) && GuestRange(Cpu, Arg(Cpu, 0), 32u)) {
        std::memset(Cpu->mem + Arg(Cpu, 0), 0, 32u);
        std::memcpy(Cpu->mem + Arg(Cpu, 0), Name.data(), Name.size());
    }
    std::lock_guard Lock(BossLock);
    const auto It = BossStorages.find(Arg(Cpu, 1));
    if (It != BossStorages.end() && IsPlainName(Name))
        BossDataFiles[Arg(Cpu, 0)] = BossStorageDir(It->second) / Name;
    else
        BossDataFiles.erase(Arg(Cpu, 0));
    Ret(Cpu) = 0u;
}

static void NsDataExist(CPUState* Cpu) {
    std::error_code Ec;
    const std::filesystem::path File = LookupBossDataFile(Arg(Cpu, 0));
    Ret(Cpu) = IsBossEnabled() && !File.empty() && std::filesystem::is_regular_file(File, Ec) ? 1u : 0u;
}

static void NsDataGetSize(CPUState* Cpu) {
    std::error_code Ec;
    const std::filesystem::path File = LookupBossDataFile(Arg(Cpu, 0));
    const uint64_t Size =
        IsBossEnabled() && !File.empty() ? static_cast<uint64_t>(std::filesystem::file_size(File, Ec)) : 0ull;
    Ret(Cpu) = static_cast<uint32_t>((Ec ? 0ull : Size) >> 32);
    RetLo(Cpu) = static_cast<uint32_t>(Ec ? 0ull : Size);
}

static void NsDataRead(CPUState* Cpu) {
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Size = Arg(Cpu, 2);
    const std::filesystem::path File = LookupBossDataFile(Arg(Cpu, 0));
    std::ifstream In(File, std::ios::binary);
    if (!IsBossEnabled() || File.empty() || !In || (Size && !GuestRange(Cpu, Buffer, Size))) {
        Ret(Cpu) = 0xC0000000u;
        return;
    }
    In.read(reinterpret_cast<char*>(Cpu->mem + Buffer), static_cast<std::streamsize>(Size));
    Ret(Cpu) = In && static_cast<uint64_t>(In.gcount()) == Size ? 0u : 0xC0000000u;
}

static void TaskWait(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}

static void TaskGetTurnState(CPUState* Cpu) {
    if (Arg(Cpu, 1) && GuestRange(Cpu, Arg(Cpu, 1), 4u)) Write32(Cpu->mem, Arg(Cpu, 1), 0u);
    Ret(Cpu) = 0x10u;
}

static void TaskGetHttpStatusCode(CPUState* Cpu) {
    if (Arg(Cpu, 1) && GuestRange(Cpu, Arg(Cpu, 1), 4u)) Write32(Cpu->mem, Arg(Cpu, 1), 0u);
    Ret(Cpu) = 200u;
}

void RegisterBossLocal(CPUState* Cpu) {
#ifdef ADDR_Initialize__Q3_2nn4boss7StorageFPCcQ3_2nn4boss11StorageKind
    OsRegister(Cpu, ADDR_Initialize__Q3_2nn4boss7StorageFPCcQ3_2nn4boss11StorageKind, StorageInitialize);
#endif
#ifdef ADDR_Exist__Q3_2nn4boss7StorageCFv
    OsRegister(Cpu, ADDR_Exist__Q3_2nn4boss7StorageCFv, StorageExist);
#endif
#ifdef ADDR_GetDataList__Q3_2nn4boss7StorageCFPQ3_2nn4boss8DataNameUiPUiT2
    OsRegister(Cpu, ADDR_GetDataList__Q3_2nn4boss7StorageCFPQ3_2nn4boss8DataNameUiPUiT2, StorageGetDataList);
#endif
#ifdef ADDR_Initialize__Q3_2nn4boss6NsDataFRCQ3_2nn4boss7StoragePCc
    OsRegister(Cpu, ADDR_Initialize__Q3_2nn4boss6NsDataFRCQ3_2nn4boss7StoragePCc, NsDataInitialize);
#endif
#ifdef ADDR_Exist__Q3_2nn4boss6NsDataCFv
    OsRegister(Cpu, ADDR_Exist__Q3_2nn4boss6NsDataCFv, NsDataExist);
#endif
#ifdef ADDR_GetSize__Q3_2nn4boss6NsDataCFv
    OsRegister(Cpu, ADDR_GetSize__Q3_2nn4boss6NsDataCFv, NsDataGetSize);
#endif
#ifdef ADDR_Read__Q3_2nn4boss6NsDataFPvUi
    OsRegister(Cpu, ADDR_Read__Q3_2nn4boss6NsDataFPvUi, NsDataRead);
#endif
#ifdef ADDR_Wait__Q3_2nn4boss4TaskFUiQ3_2nn4boss13TaskWaitState
    OsRegister(Cpu, ADDR_Wait__Q3_2nn4boss4TaskFUiQ3_2nn4boss13TaskWaitState, TaskWait);
#endif
#ifdef ADDR_GetTurnState__Q3_2nn4boss4TaskCFPUi
    OsRegister(Cpu, ADDR_GetTurnState__Q3_2nn4boss4TaskCFPUi, TaskGetTurnState);
#endif
#ifdef ADDR_GetHttpStatusCode__Q3_2nn4boss4TaskCFPUi
    OsRegister(Cpu, ADDR_GetHttpStatusCode__Q3_2nn4boss4TaskCFPUi, TaskGetHttpStatusCode);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
