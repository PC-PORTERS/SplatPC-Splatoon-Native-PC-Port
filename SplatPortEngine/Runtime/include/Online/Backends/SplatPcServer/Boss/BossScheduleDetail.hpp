#pragma once

#include "Online/Backends/SplatPcServer/Boss/BossSchedule.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss::BossDetail {

inline constexpr int64_t SecondUs = 1000000;
inline constexpr int64_t EpochUs = 1432771200 * SecondUs;

const std::vector<std::pair<std::string, int>>& Maps();
const std::vector<std::string>& Rules();
const std::vector<int>& WeaponSets();
const std::vector<const char*>& Regions();
const std::vector<const char*>& Langs();

[[noreturn]] void Fail(const std::string& Reason);
int64_t FloorDiv(int64_t A, int64_t B);
bool Truthy(const SchedulePlan& Value);
int64_t ToInt(const SchedulePlan& Value, const char* What);
SchedulePlan MapId(const SchedulePlan& M);
std::string RuleName(const SchedulePlan& R);
std::string DateText(const SchedulePlan& Value);
SchedulePlan MergedPlan(const SchedulePlan& Defaults, const SchedulePlan& Input);
SchedulePlan ReadPlanFile(const std::filesystem::path& Path, const SchedulePlan& Defaults);
bool WriteFileAtomic(const std::filesystem::path& Path, std::filesystem::path Tmp, const std::string& Content);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss::BossDetail
