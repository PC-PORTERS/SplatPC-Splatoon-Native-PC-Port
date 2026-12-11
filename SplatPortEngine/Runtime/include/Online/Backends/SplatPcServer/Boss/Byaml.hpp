#pragma once

#include <nlohmann/json.hpp>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

std::string ByamlDump(const nlohmann::ordered_json& Root);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss
