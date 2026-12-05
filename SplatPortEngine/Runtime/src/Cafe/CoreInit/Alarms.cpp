#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

static constexpr uint32_t OsAlarmHandlerOff = 0x04u;
static constexpr uint32_t OsAlarmGroupOff = 0x10u;
static constexpr uint32_t OsAlarmNextOff = 0x18u;
static constexpr uint32_t OsAlarmPeriodOff = 0x20u;
static constexpr uint32_t AlarmStorageSize = 0x8000u;
static constexpr uint32_t AlarmContextOff = 0x100u;

struct PendingAlarm {
    uint64_t Next{0};
    uint64_t Period{0};
    uint64_t Generation{0};
    uint32_t Handler{0};
    uint32_t Core{1};
    bool Firing{false};
};

struct AlarmServiceState {
    std::mutex Mutex;
    std::condition_variable Changed;
    std::unordered_map<uint32_t, PendingAlarm> Pending;
    bool Started{false};
    bool Stopping{false};
    std::thread Worker;
    uint64_t Generation{0};
    CPUState Cpu{};
    uint32_t Storage{0};
    std::atomic<uint32_t> Core{1};
};

static AlarmServiceState& GetAlarmService() {
    static auto* State = new AlarmServiceState;
    return *State;
}

uint64_t AlarmAdd(uint64_t Base, uint64_t Delta) {
    const uint64_t Max = (std::numeric_limits<uint64_t>::max)();
    return Delta > Max - Base ? Max : (Base + Delta);
}

uint64_t AlarmFirstPeriodic(uint64_t Start, uint64_t Period, uint64_t Now) {
    if (Start > Now) return Start;
    const uint64_t Steps = (Now - Start) / Period + 1u;
    return AlarmAdd(Start, Steps * Period);
}

uint64_t AlarmNextPeriodic(uint64_t Previous, uint64_t Period, uint64_t Now) {
    return AlarmFirstPeriodic(AlarmAdd(Previous, Period), Period, Now);
}

static uint64_t AlarmNow() {
    return AlarmAdd(BaseTimeTicks(), SystemTicks());
}

static void FireAlarm(AlarmServiceState& Service, uint32_t AlarmAddr, const PendingAlarm& Alarm) {
    CPUState Call = Service.Cpu;
    Call.r[1] = (Service.Storage + AlarmStorageSize - 16u) & ~15u;
    Write32(Call.mem, Call.r[1], 0u);
    std::memset(Call.mem + Service.Storage + AlarmContextOff, 0, 0x400u);
    Call.r[3] = AlarmAddr;
    Call.r[4] = Service.Storage + AlarmContextOff;
    Call.lr = 0u;
    Service.Core.store(Alarm.Core);

    struct ScopeGuard {
        uint32_t PrevThread = SystemThreadId;
        std::atomic<uint32_t>* PrevCore = ThreadCoreSlot;
        explicit ScopeGuard(AlarmServiceState& S) {
            SystemThreadId = S.Storage;
            ThreadCoreSlot = &S.Core;
        }
        ~ScopeGuard() {
            SystemThreadId = PrevThread;
            ThreadCoreSlot = PrevCore;
        }
    } Scope(Service);

    try {
        Dispatch(&Call, Alarm.Handler);
    } catch (const std::exception& Ex) {
        Utils::TraceLog(Utils::LogLevel::Warning, "alarm", "%08X: %s", Alarm.Handler, Ex.what());
    } catch (...) {
        Utils::TraceLog(Utils::LogLevel::Warning, "alarm", "%08X: handler failed", Alarm.Handler);
    }
}

static void AlarmThreadLoop() {
    auto& Service = GetAlarmService();
    std::unique_lock Lock(Service.Mutex);
    while (!Service.Stopping) {
        if (Service.Pending.empty()) {
            Service.Changed.wait(Lock);
            continue;
        }
        auto Due = Service.Pending.begin();
        for (auto It = Service.Pending.begin(); It != Service.Pending.end(); ++It) {
            if (It->second.Next < Due->second.Next) Due = It;
        }
        const uint64_t Now = AlarmNow();
        if (Due->second.Next > Now) {
            const auto Deadline = TimeoutDeadline(Due->second.Next - BaseTimeTicks(), TimerClock, BootTime);
            Service.Changed.wait_until(Lock, Deadline);
            continue;
        }
        const uint32_t Address = Due->first;
        const PendingAlarm Alarm = Due->second;
        Due->second.Firing = true;
        Lock.unlock();
        FireAlarm(Service, Address, Alarm);
        Lock.lock();
        const auto Current = Service.Pending.find(Address);
        if (Current != Service.Pending.end() && Current->second.Generation == Alarm.Generation) {
            if (Alarm.Period) {
                Current->second.Next = AlarmNextPeriodic(Alarm.Next, Alarm.Period, AlarmNow());
                Current->second.Firing = false;
                Write64(Service.Cpu.mem, Address + OsAlarmNextOff, Current->second.Next);
            } else {
                Service.Pending.erase(Current);
            }
        }
    }
}

bool ScheduleAlarmEntry(CPUState* Cpu, uint32_t Alarm, uint64_t Next, uint64_t Period, uint32_t Handler) {
    auto& Service = GetAlarmService();
    {
        std::lock_guard Guard(Service.Mutex);
        if (Service.Stopping) return false;
        if (!Service.Started) {
            Service.Storage = CoreInitAllocSystemBlock(AlarmStorageSize);
            if (!Service.Storage) throw std::runtime_error("Alarm storage allocation failed");
            Service.Cpu = *Cpu;
            Service.Stopping = false;
            Service.Worker = std::thread(AlarmThreadLoop);
            Service.Started = true;
            static const bool Registered = [] {
                std::atexit(CoreInitAlarmShutdown);
                return true;
            }();
            (void)Registered;
        }
        if (Service.Cpu.mem != Cpu->mem) throw std::runtime_error("Alarm service belongs to another guest arena");
        Write32(Cpu->mem, Alarm + OsAlarmHandlerOff, Handler);
        Write64(Cpu->mem, Alarm + OsAlarmNextOff, Next);
        Write64(Cpu->mem, Alarm + OsAlarmPeriodOff, Period);
        Service.Pending[Alarm] = PendingAlarm{Next, Period, ++Service.Generation, Handler, CurrentCore(), false};
    }
    Service.Changed.notify_all();
    return true;
}

void CancelAlarmEntry(uint32_t Alarm) {
    std::lock_guard Guard(GetAlarmService().Mutex);
    GetAlarmService().Pending.erase(Alarm);
}

bool EraseAlarmEntry(uint32_t Alarm) {
    std::lock_guard Guard(GetAlarmService().Mutex);
    return GetAlarmService().Pending.erase(Alarm) != 0;
}

void CancelAlarmGroupEntries(uint32_t Group) {
    std::lock_guard Guard(GetAlarmService().Mutex);
    auto& Pending = GetAlarmService().Pending;
    for (auto It = Pending.begin(); It != Pending.end();) {
        It =
            Read32(GetAlarmService().Cpu.mem, It->first + OsAlarmGroupOff) == Group ? Pending.erase(It) : std::next(It);
    }
}

} // namespace CoreInitDetail

void CoreInitAlarmShutdown() {
    auto& Service = CoreInitDetail::GetAlarmService();
    {
        std::lock_guard Guard(Service.Mutex);
        Service.Stopping = true;
        Service.Pending.clear();
    }
    Service.Changed.notify_all();
    if (Service.Worker.joinable()) {
        if (Service.Worker.get_id() == std::this_thread::get_id())
            Service.Worker.detach();
        else
            Service.Worker.join();
    }
    std::lock_guard Guard(Service.Mutex);
    Service.Started = false;
}

} // namespace SplatPortEngine::Runtime::Cafe
