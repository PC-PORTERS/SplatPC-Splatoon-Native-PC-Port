#pragma once

#include <filesystem>
#include <string>

namespace SplatPortEngine::Runtime::Online {

struct Attestation {
    std::string Version;
    std::string Code;
};

std::filesystem::path ResolveIntegrityRoot(const std::filesystem::path& GameDir,
                                           const std::filesystem::path& DefaultRoot = {});
Attestation AttestInstall(const std::filesystem::path& Root, std::string Version = {});

} // namespace SplatPortEngine::Runtime::Online
