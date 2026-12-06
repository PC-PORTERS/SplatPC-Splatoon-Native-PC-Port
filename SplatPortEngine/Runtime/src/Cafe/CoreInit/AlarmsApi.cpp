#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static constexpr uint32_t OsAlarmTag = 0x614C724Du; // 'aLrM'
static constexpr uint32_t OsAlarmSize = 0x58u;
static constexpr uint32_t OsAlarmUserDataOff = 0x54u;

static uint64_t AlarmNow() {
    return AlarmAdd(BaseTimeTicks(), SystemTicks());
}

static void OSCreateAlarm(CPUState* Cpu) {
    const uint32_t Alarm = Arg(Cpu, 0);
    if (!Alarm || !MemoryAccessible(Cpu->mem, Alarm, OsAlarmSize)) return;
    CancelAlarmEntry(Alarm);
    std::memset(Cpu->mem + Alarm, 0, OsAlarmSize);
    Write32(Cpu->mem, Alarm, OsAlarmTag);
}

static void OSSetAlarm(CPUState* Cpu) {
    const uint64_t Delay = (uint64_t(Cpu->r[5]) << 32) | Cpu->r[6];
    const uint32_t Alarm = Arg(Cpu, 0), Handler = Cpu->r[7];
    if (static_cast<int64_t>(Delay) <= 0) {
        Ret(Cpu) = 1u;
        return;
    }
    if (!Alarm || !Handler || !MemoryAccessible(Cpu->mem, Alarm, OsAlarmSize)) {
        Ret(Cpu) = 0u;
        return;
    }
    Ret(Cpu) = ScheduleAlarmEntry(Cpu, Alarm, AlarmAdd(AlarmNow(), Delay), 0u, Handler) ? 1u : 0u;
}

static void OSSetPeriodicAlarm(CPUState* Cpu) {
    const uint64_t Start = (uint64_t(Cpu->r[5]) << 32) | Cpu->r[6];
    const uint64_t Period = (uint64_t(Cpu->r[7]) << 32) | Cpu->r[8];
    const uint32_t Alarm = Arg(Cpu, 0), Handler = Cpu->r[9];
    if (static_cast<int64_t>(Period) <= 0) {
        Ret(Cpu) = 1u;
        return;
    }
    if (!Alarm || !Handler || !MemoryAccessible(Cpu->mem, Alarm, OsAlarmSize)) {
        Ret(Cpu) = 0u;
        return;
    }
    Ret(Cpu) = ScheduleAlarmEntry(Cpu, Alarm, AlarmFirstPeriodic(Start, Period, AlarmNow()), Period, Handler) ? 1u : 0u;
}

static void OSCancelAlarm(CPUState* Cpu) {
    Ret(Cpu) = EraseAlarmEntry(Arg(Cpu, 0)) ? 1u : 0u;
}

static void OSCancelAlarms(CPUState* Cpu) {
    const uint32_t Group = Arg(Cpu, 0);
    if (Group != 0u && Group != ~0u) CancelAlarmGroupEntries(Group);
}

static void OSSetAlarmUserData(CPUState* Cpu) {
    const uint32_t Alarm = Arg(Cpu, 0);
    if (Alarm && MemoryAccessible(Cpu->mem, Alarm, OsAlarmSize))
        Write32(Cpu->mem, Alarm + OsAlarmUserDataOff, Arg(Cpu, 1));
}

static void OSGetAlarmUserData(CPUState* Cpu) {
    const uint32_t Alarm = Arg(Cpu, 0);
    Ret(Cpu) =
        (Alarm && MemoryAccessible(Cpu->mem, Alarm, OsAlarmSize)) ? Read32(Cpu->mem, Alarm + OsAlarmUserDataOff) : 0u;
}

void RegisterAlarms(CPUState* Cpu) {
#ifdef ADDR_OSCreateAlarm
    OsRegister(Cpu, ADDR_OSCreateAlarm, OSCreateAlarm);
#endif
#ifdef ADDR_OSSetAlarm
    OsRegister(Cpu, ADDR_OSSetAlarm, OSSetAlarm);
#endif
#ifdef ADDR_OSSetPeriodicAlarm
    OsRegister(Cpu, ADDR_OSSetPeriodicAlarm, OSSetPeriodicAlarm);
#endif
#ifdef ADDR_OSCancelAlarm
    OsRegister(Cpu, ADDR_OSCancelAlarm, OSCancelAlarm);
#endif
#ifdef ADDR_OSCancelAlarms
    OsRegister(Cpu, ADDR_OSCancelAlarms, OSCancelAlarms);
#endif
#ifdef ADDR_OSSetAlarmUserData
    OsRegister(Cpu, ADDR_OSSetAlarmUserData, OSSetAlarmUserData);
#endif
#ifdef ADDR_OSGetAlarmUserData
    OsRegister(Cpu, ADDR_OSGetAlarmUserData, OSGetAlarmUserData);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
