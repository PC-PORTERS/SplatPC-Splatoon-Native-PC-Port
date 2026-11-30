#include "Log.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace SplatPortEngine::Mods::Atmosphere {

static const SplatModHost* HostPtr = nullptr;

void SetHostHandle(const SplatModHost* Host) {
    HostPtr = Host;
}
const SplatModHost* GetHostHandle() {
    return HostPtr;
}

static void ForwardLog(SplatModLogLevel Level, const char* Tag, const char* Fmt, va_list Args) {
    if (!HostPtr || !HostPtr->log || !Fmt) return;

    char Buffer[2048];
    const int Count = std::vsnprintf(Buffer, sizeof(Buffer), Fmt, Args);
    if (Count < 0) return;

    const size_t Limit = std::min<size_t>(static_cast<size_t>(Count), sizeof(Buffer) - 1);
    Buffer[Limit] = '\0';
    HostPtr->log(Level, Tag ? Tag : "atmosphere", "%s", Buffer);
}

void LogInfo(const char* Tag, const char* Fmt, ...) {
    va_list Args;
    va_start(Args, Fmt);
    ForwardLog(SPLATMOD_LOG_INFO, Tag, Fmt, Args);
    va_end(Args);
}

void LogWarn(const char* Tag, const char* Fmt, ...) {
    va_list Args;
    va_start(Args, Fmt);
    ForwardLog(SPLATMOD_LOG_WARN, Tag, Fmt, Args);
    va_end(Args);
}

void LogError(const char* Tag, const char* Fmt, ...) {
    va_list Args;
    va_start(Args, Fmt);
    ForwardLog(SPLATMOD_LOG_ERROR, Tag, Fmt, Args);
    va_end(Args);
}

void LogDebug(const char* Tag, const char* Fmt, ...) {
    va_list Args;
    va_start(Args, Fmt);
    ForwardLog(SPLATMOD_LOG_DEBUG, Tag, Fmt, Args);
    va_end(Args);
}

bool GetEnvFlag(const char* Name, bool DefaultValue) {
    const std::string Value = Utils::GetEnv(Name);
    if (Value == "0") return false;
    if (Value == "1") return true;
    return DefaultValue;
}

float GetEnvFloat(const char* Name, float DefaultValue) {
    const std::string Value = Utils::GetEnv(Name);
    if (Value.empty()) return DefaultValue;
    return static_cast<float>(std::atof(Value.c_str()));
}

uint64_t GetEnvU64(const char* Name, uint64_t DefaultValue) {
    const std::string Value = Utils::GetEnv(Name);
    if (Value.empty()) return DefaultValue;
    return static_cast<uint64_t>(std::strtoull(Value.c_str(), nullptr, 10));
}

std::string GetEnvString(const char* Name) {
    return Utils::GetEnv(Name);
}

} // namespace SplatPortEngine::Mods::Atmosphere
