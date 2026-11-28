#pragma once

#include <filesystem>
#include <istream>
#include <map>
#include <string>

namespace SplatPortEngine::Runtime::Online {

using SettingMap = std::map<std::string, std::string>;

SettingMap ParseSettingsStream(std::istream& In);
std::filesystem::path SettingsFilePath();
std::string ResolveSetting(const char* EnvName, const std::string& Key, const std::string& Fallback);
bool UpdateSettingsFile(const SettingMap& Updates, const std::filesystem::path& Path = SettingsFilePath());

} // namespace SplatPortEngine::Runtime::Online
