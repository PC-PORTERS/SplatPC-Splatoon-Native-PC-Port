#pragma once

#include <cstdint>

namespace SplatPortEngine::Mods::DiscordRpc {

struct SceneActivity {
    const char* State;
    const char* Details;
    const char* LargeImage;
    const char* LargeText;
};

// Maps Splatoon scene type IDs to human-readable Discord Rich Presence strings.
inline SceneActivity MapSceneActivity(int SceneType, uint64_t SwapCount) {
    const char* LargeText = "Splatoon Native PC Port";

    switch (SceneType) {
    case 1: return {"Octo Valley", "World Map", "default", LargeText};
    case 2: return {"Octo Valley", "Single Player Mission", "default", LargeText};
    case 3: return {"Inkopolis Plaza", "Exploring Inkopolis", "default", LargeText};
    case 4: return {"Battle Lobby", "Preparing for Match", "turf_war", LargeText};
    case 5: return {"Tutorial", "Welcome to Inkopolis", "default", LargeText};
    case 6: return {"Tutorial", "Learning the Controls", "default", LargeText};
    case 7: return {"Online Battle", "Turf War", "turf_war", LargeText};
    case 8: return {"Battle Dojo", "Local 2-Player Battle", "default", LargeText};
    case 9: return {"Booyah Base", "Shopping for Gear", "default", LargeText};
    case 10: return {"Shooting Range", "Testing Weapons", "default", LargeText};
    case 11: return {"Customize Screen", "Changing Gear & Weapons", "default", LargeText};
    default:
        if (SwapCount < 300) return {"Booting Game", "Loading...", "default", LargeText};
        return {"Title Screen", "In Menus", "default", LargeText};
    }
}

} // namespace SplatPortEngine::Mods::DiscordRpc
