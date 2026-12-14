#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Online/OnlineManager.hpp"

#include <array>
#include <chrono>

namespace SplatPortEngine::Runtime::Cafe {

static std::array<int32_t, 10> CalendarFromSeconds(int64_t SecondsSince2000, int32_t Usec = 0) {
    constexpr int64_t SecondsPerDay = 86400;
    int64_t Days = SecondsSince2000 / SecondsPerDay;
    int64_t Rest = SecondsSince2000 % SecondsPerDay;
    if (Rest < 0) {
        Rest += SecondsPerDay;
        --Days;
    }

    // Civil date from days since 1970 (2000-01-01 is day 10957 after 1970).
    const int64_t Z = Days + 10957 + 719468;
    const int64_t Era = (Z >= 0 ? Z : Z - 146096) / 146097;
    const int64_t Doe = Z - Era * 146097;
    const int64_t Yoe = (Doe - Doe / 1460 + Doe / 36524 - Doe / 146096) / 365;
    const int64_t Doy = Doe - (365 * Yoe + Yoe / 4 - Yoe / 100);
    const int64_t Mp = (5 * Doy + 2) / 153;
    const int64_t Mday = Doy - (153 * Mp + 2) / 5 + 1;
    const int64_t Month = Mp < 10 ? Mp + 3 : Mp - 9;
    const int64_t Year = Yoe + Era * 400 + (Month <= 2);
    const bool Leap = (Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0;
    static constexpr int DaysBeforeMonth[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const int64_t Yday = DaysBeforeMonth[Month - 1] + Mday - 1 + (Leap && Month > 2);
    const int64_t Wday = ((Days + 6) % 7 + 7) % 7;

    return {static_cast<int32_t>(Rest % 60),
            static_cast<int32_t>(Rest / 60 % 60),
            static_cast<int32_t>(Rest / 3600),
            static_cast<int32_t>(Mday),
            static_cast<int32_t>(Month - 1),
            static_cast<int32_t>(Year),
            static_cast<int32_t>(Wday),
            static_cast<int32_t>(Yday),
            Usec / 1000,
            Usec % 1000};
}

static void ACPGetNetworkTime(CPUState* Cpu) {
    if (!Online::OnlineManager::IsOnline()) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }

    const uint32_t TimeOut = Arg(Cpu, 0);
    const uint32_t ValidOut = Arg(Cpu, 1);
    if (!TimeOut || !ValidOut || uint64_t(TimeOut) + 8u > Cpu->guest_memory_size ||
        uint64_t(ValidOut) + 4u > Cpu->guest_memory_size || !MemoryAccessible(Cpu->mem, TimeOut, 8u) ||
        !MemoryAccessible(Cpu->mem, ValidOut, 4u)) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }

    constexpr int64_t CafeEpochUnixSeconds = 946684800ll;
    const int64_t Seconds =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() -
        CafeEpochUnixSeconds;
    Write32(Cpu->mem, TimeOut, static_cast<uint32_t>(static_cast<uint64_t>(Seconds) >> 32));
    Write32(Cpu->mem, TimeOut + 4u, static_cast<uint32_t>(Seconds));
    Write32(Cpu->mem, ValidOut, 1u);
    Ret(Cpu) = 0u;
}

static void ACPConvertNetworkTimeToOSCalendarTime(CPUState* Cpu) {
    const int64_t Seconds = static_cast<int64_t>((uint64_t(Arg(Cpu, 0)) << 32) | Arg(Cpu, 1));
    const uint32_t Out = Arg(Cpu, 2);
    if (!Out || uint64_t(Out) + 40u > Cpu->guest_memory_size || !MemoryAccessible(Cpu->mem, Out, 40u)) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }

    const auto Fields = CalendarFromSeconds(Seconds);
    for (uint32_t I = 0; I < Fields.size(); ++I) Write32(Cpu->mem, Out + 4u * I, static_cast<uint32_t>(Fields[I]));
    Ret(Cpu) = 0u;
}

void RegisterAcpNetworkTime(CPUState* Cpu) {
#ifdef ADDR_ACPGetNetworkTime
    OsRegister(Cpu, ADDR_ACPGetNetworkTime, ACPGetNetworkTime);
#endif
#ifdef ADDR_ACPConvertNetworkTimeToOSCalendarTime
    OsRegister(Cpu, ADDR_ACPConvertNetworkTimeToOSCalendarTime, ACPConvertNetworkTimeToOSCalendarTime);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
