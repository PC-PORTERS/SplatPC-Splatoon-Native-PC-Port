#pragma once

#include "SplatModApi.hpp"

#include <cstdint>
#include <string>

namespace SplatPortEngine::Mods::Atmosphere {

void SetHostHandle(const SplatModHost* Host);
const SplatModHost* GetHostHandle();

void LogInfo(const char* Tag, const char* Fmt, ...);
void LogWarn(const char* Tag, const char* Fmt, ...);
void LogError(const char* Tag, const char* Fmt, ...);
void LogDebug(const char* Tag, const char* Fmt, ...);

bool GetEnvFlag(const char* Name, bool DefaultValue);
float GetEnvFloat(const char* Name, float DefaultValue);
uint64_t GetEnvU64(const char* Name, uint64_t DefaultValue);
std::string GetEnvString(const char* Name);

} // namespace SplatPortEngine::Mods::Atmosphere
