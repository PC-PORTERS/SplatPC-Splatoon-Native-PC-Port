#pragma once

#include <nlohmann/json.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

using SchedulePlan = nlohmann::ordered_json;

int64_t UnixMicrosNow();
int64_t ParseIsoDate(const std::string& Text);
std::string FormatIsoDate(int64_t Micros);

SchedulePlan DefaultSchedulePlan();
SchedulePlan DefaultFestivalPlan();
SchedulePlan BuildSchedule(const SchedulePlan& Plan, int64_t NowMicros);
SchedulePlan BuildFestival(const SchedulePlan& Plan);
std::string EmptyBfres(const std::string& Name);
std::vector<std::string> WriteBossFiles(const std::filesystem::path& BossDir, int64_t NowMicros);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss
