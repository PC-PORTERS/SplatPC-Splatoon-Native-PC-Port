#include "Online/Backends/SplatPcServer/Boss/BossScheduleDetail.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

namespace BossDetail {

[[noreturn]] void Fail(const std::string& Reason) {
    throw std::invalid_argument(Reason);
}
int64_t FloorDiv(int64_t A, int64_t B) {
    return A / B - ((A % B != 0) && ((A < 0) != (B < 0)));
}

bool Truthy(const SchedulePlan& V) {
    if (V.is_null()) return false;
    if (V.is_boolean()) return V.get<bool>();
    if (V.is_number()) return V.get<double>() != 0.0;
    if (V.is_string() || V.is_array() || V.is_object()) return !V.empty();
    return true;
}

int64_t ToInt(const SchedulePlan& V, const char* What) {
    if (V.is_boolean()) return V.get<bool>() ? 1 : 0;
    if (V.is_number_integer()) return V.get<int64_t>();
    if (V.is_number_float() && std::isfinite(V.get<double>())) return int64_t(V.get<double>());
    if (V.is_string()) {
        std::string Text = V.get<std::string>();
        Text.erase(0, Text.find_first_not_of(" \t\r\n"));
        if (!Text.empty()) Text.erase(Text.find_last_not_of(" \t\r\n") + 1);
        char* End = nullptr;
        const long long N = std::strtoll(Text.c_str(), &End, 10);
        if (!Text.empty() && End && !*End) return N;
    }
    Fail(std::string(What) + ": not a whole number");
}

} // namespace BossDetail

int64_t UnixMicrosNow() {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

int64_t ParseIsoDate(const std::string& Raw) {
    const char* S = Raw.c_str();
    auto Digits = [&](int Count, int& Val) {
        Val = 0;
        for (int I = 0; I < Count; ++I) {
            if (*S < '0' || *S > '9') return false;
            Val = Val * 10 + (*S++ - '0');
        }
        return true;
    };
    int Year = 0, Month = 0, Day = 0, Hour = 0, Minute = 0, Second = 0;
    int64_t Micros = 0;
    if (!Digits(4, Year) || *S++ != '-' || !Digits(2, Month) || *S++ != '-' || !Digits(2, Day))
        BossDetail::Fail("bad date " + Raw);
    bool HasZone = false;
    int64_t Offset = 0;
    if (*S) {
        ++S;
        if (!Digits(2, Hour)) BossDetail::Fail("bad date " + Raw);
        if (*S == ':') {
            ++S;
            if (!Digits(2, Minute)) BossDetail::Fail("bad date " + Raw);
            if (*S == ':') {
                ++S;
                if (!Digits(2, Second)) BossDetail::Fail("bad date " + Raw);
                if (*S == '.' || *S == ',') {
                    ++S;
                    int Count = 0;
                    int64_t Frac = 0;
                    while (*S >= '0' && *S <= '9' && Count < 6) Frac = Frac * 10 + (*S++ - '0'), ++Count;
                    if (Count != 3 && Count != 6) BossDetail::Fail("bad date " + Raw);
                    while (Count++ < 6) Frac *= 10;
                    Micros = Frac;
                }
            }
        }
        if (*S == 'Z' || *S == '+' || *S == '-') {
            HasZone = true;
            const int Sign = *S == '-' ? -1 : 1;
            if (*S++ != 'Z') {
                int Zh = 0, Zm = 0;
                if (!Digits(2, Zh)) BossDetail::Fail("bad date " + Raw);
                if (*S == ':') ++S;
                if (*S && !Digits(2, Zm)) BossDetail::Fail("bad date " + Raw);
                Offset = Sign * (int64_t(Zh) * 3600 + Zm * 60) * BossDetail::SecondUs;
            }
        }
        if (*S) BossDetail::Fail("bad date " + Raw);
    }
    if (Month < 1 || Month > 12 || Day < 1 || Day > 31 || Hour > 23 || Minute > 59 || Second > 59)
        BossDetail::Fail("bad date " + Raw);
    static const int DaysInMonth[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool Leap = (Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0;
    if (Day > DaysInMonth[Month - 1] || (Month == 2 && Day == 29 && !Leap)) BossDetail::Fail("bad date " + Raw);
    if (!HasZone) {
        std::tm Local{};
        Local.tm_year = Year - 1900;
        Local.tm_mon = Month - 1;
        Local.tm_mday = Day;
        Local.tm_hour = Hour;
        Local.tm_min = Minute;
        Local.tm_sec = Second;
        Local.tm_isdst = -1;
        const std::time_t T = std::mktime(&Local);
        if (T == -1) BossDetail::Fail("bad date " + Raw);
        return int64_t(T) * BossDetail::SecondUs + Micros;
    }
    const int Y = Year - (Month <= 2);
    const int Era = (Y >= 0 ? Y : Y - 399) / 400;
    const unsigned Yoe = unsigned(Y - Era * 400);
    const unsigned Doy = (153 * (Month + (Month > 2 ? -3 : 9)) + 2) / 5 + Day - 1;
    const unsigned Doe = Yoe * 365 + Yoe / 4 - Yoe / 100 + Doy;
    const int64_t Days = int64_t(Era) * 146097 + int64_t(Doe) - 719468;
    return ((Days * 24 + Hour) * 3600 + Minute * 60 + Second) * BossDetail::SecondUs + Micros - Offset;
}

std::string FormatIsoDate(int64_t Micros) {
    const int64_t Seconds = BossDetail::FloorDiv(Micros, BossDetail::SecondUs);
    const int64_t Days = BossDetail::FloorDiv(Seconds, 86400);
    const int64_t Rest = Seconds - Days * 86400;
    const int64_t Z = Days + 719468;
    const int64_t Era = (Z >= 0 ? Z : Z - 146096) / 146097;
    const unsigned Doe = unsigned(Z - Era * 146097);
    const unsigned Yoe = (Doe - Doe / 1460 + Doe / 36524 - Doe / 146096) / 365;
    const unsigned Doy = Doe - (365 * Yoe + Yoe / 4 - Yoe / 100);
    const unsigned Mp = (5 * Doy + 2) / 153;
    const unsigned D = Doy - (153 * Mp + 2) / 5 + 1;
    const unsigned M = Mp < 10 ? Mp + 3 : Mp - 9;
    const int64_t Y = int64_t(Yoe) + Era * 400 + (M <= 2);
    char Buf[64];
    std::snprintf(Buf, sizeof(Buf), "%04lld-%02u-%02uT%02d:%02d:%02dZ", static_cast<long long>(Y), M, D,
                  int(Rest / 3600), int(Rest / 60 % 60), int(Rest % 60));
    return Buf;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss
