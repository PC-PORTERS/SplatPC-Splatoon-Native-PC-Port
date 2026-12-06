#pragma once

#include "Online/BossSchedule.hpp"
#include "Online/IntegrityProof.hpp"
#include "Online/OnlineBoot.hpp"
#include "Online/OnlineIdentity.hpp"

#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace SplatPortEngine::Runtime::Online::BootDetail {

inline constexpr auto RelayInterval = std::chrono::seconds(5);
inline constexpr int HttpTimeoutMs = 6000;
inline constexpr int64_t MaxSavedTokenAgeSec = 11 * 3600;

struct RelayState {
    std::mutex Mutex;
    std::condition_variable Wake;
    bool Stop{false};
};

std::mutex& StateMutex();
std::shared_ptr<RelayState>& ActiveRelay();
std::thread& LoginThread();
LoginStatus& Status();

nlohmann::json BuildClientProof(const Attestation& Proof);
Attestation ReadInstallProof(const std::filesystem::path& GameDir);
std::vector<std::string> RefreshBossFiles(const std::filesystem::path& GameDir);
bool MarkerMatches(const std::filesystem::path& GameDir, const std::string& RegisterUrl);
void RefreshStatusFilesLocked(const std::filesystem::path& GameDir, const std::string& RegisterUrl);
void StopRelayLocked();
void SpawnRelayLocked(const std::string& RegisterUrl, const std::string& Server, const std::string& Pseudo,
                      const std::filesystem::path& GameDir, const std::filesystem::path& FriendsDir,
                      const std::string& InitialToken, bool SkipRegister);

} // namespace SplatPortEngine::Runtime::Online::BootDetail
