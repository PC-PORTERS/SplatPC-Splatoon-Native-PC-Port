#include "Mods/ModLoader.hpp"
#include "SceneMapper.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("Discord RPC scene mapper uses logo asset and accurate scenes", "[mods][discord_rpc]") {
    using namespace SplatPortEngine::Mods::DiscordRpc;

    for (int SceneType = -1; SceneType <= 17; ++SceneType) {
        const SceneActivity Early = MapSceneActivity(SceneType, 60u);
        REQUIRE(std::string(Early.LargeImage) == "logo");
        REQUIRE(Early.State != nullptr);
        REQUIRE(Early.Details != nullptr);
        REQUIRE(Early.LargeText != nullptr);

        const SceneActivity Later = MapSceneActivity(SceneType, 600u);
        REQUIRE(std::string(Later.LargeImage) == "logo");
    }

    REQUIRE(std::string(MapSceneActivity(2, 600u).State) == "Inkopolis Plaza");
    REQUIRE(std::string(MapSceneActivity(10, 600u).State) == "Credits");
    REQUIRE(std::string(MapSceneActivity(-1, 60u).State) == "Booting Game");
    REQUIRE(std::string(MapSceneActivity(-1, 600u).State) == "Title Screen");
}

#ifdef SPLATPORT_DISCORD_RPC_MOD_PATH
TEST_CASE("DiscordRpcMod loads, polls frame swaps, and shuts down cleanly", "[mods][discord_rpc][lifecycle]") {
    namespace Fs = std::filesystem;

    std::vector<uint8_t> Mem(0x20000u, 0u);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.guest_memory_size = Mem.size();

    Runtime::Mods::UnloadModsForTest();
    const Fs::path TmpDir = Fs::temp_directory_path() / "splatport_discord_rpc_test";
    std::error_code Ec;
    Fs::remove_all(TmpDir, Ec);
    Fs::create_directories(TmpDir, Ec);

    const std::string TmpDirStr = TmpDir.string();
    Runtime::Mods::SetModsDirForTest(TmpDirStr.c_str());
    Runtime::Mods::SetDispatchCpuForTest(&Cpu);

    REQUIRE(Runtime::Mods::LoadModFromPath(SPLATPORT_DISCORD_RPC_MOD_PATH, 288u));
    REQUIRE(Runtime::Mods::HasMods());
    REQUIRE(Runtime::Mods::IsModEnabled("com.splatport.discord_rpc"));

    Runtime::Mods::OnFrameSwap(nullptr, 60u);
    Runtime::Mods::OnFrameSwap(nullptr, 300u);

    Runtime::Mods::UnloadModsForTest();
    REQUIRE_FALSE(Runtime::Mods::HasMods());
    Fs::remove_all(TmpDir, Ec);
}
#endif

} // namespace SplatPortEngine::Tests
