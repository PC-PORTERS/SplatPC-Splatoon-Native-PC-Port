#pragma once

#include <filesystem>
#include <string>

namespace SplatPortEngine::Runtime {

std::filesystem::path ExeDirectory();
std::filesystem::path ResolveSettingsPath();
std::filesystem::path ResolveModsDirectory();
std::filesystem::path ResolveUserFile(const std::string& FileName);
std::filesystem::path ResolveContentRoot();
std::filesystem::path ResolveSaveRoot();

} // namespace SplatPortEngine::Runtime
