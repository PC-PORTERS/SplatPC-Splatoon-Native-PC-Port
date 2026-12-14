#pragma once

#include <cstdint>

namespace SplatPortEngine::Mods::DiscordRpc {

inline constexpr const char* DefaultLogoAsset = "logo";
inline constexpr const char* DefaultLargeText = "Splatoon Native PC Port";

struct SceneActivity {
    const char* State;
    const char* Details;
    const char* LargeImage;
    const char* LargeText;
};

// Maps Splatoon scene type IDs to human-readable Discord Rich Presence strings.
inline SceneActivity MapSceneActivity(int SceneType, uint64_t SwapCount) {
    switch (SceneType) {
    case 1: return {"Octo Valley", "World Map", DefaultLogoAsset, DefaultLargeText};
    case 2: return {"Inkopolis Plaza", "Exploring Inkopolis", DefaultLogoAsset, DefaultLargeText};
    case 3: return {"Octo Valley", "Single Player Mission", DefaultLogoAsset, DefaultLargeText};
    case 4: return {"Battle Lobby", "Preparing for Match", DefaultLogoAsset, DefaultLargeText};
    case 5: return {"Tutorial", "Welcome to Inkopolis", DefaultLogoAsset, DefaultLargeText};
    case 6: return {"Tutorial", "Learning the Controls", DefaultLogoAsset, DefaultLargeText};
    case 7: return {"Online Battle", "Turf War", DefaultLogoAsset, DefaultLargeText};
    case 8: return {"Battle Dojo", "Local 2-Player Battle", DefaultLogoAsset, DefaultLargeText};
    case 9: return {"Booyah Base", "Shopping for Gear", DefaultLogoAsset, DefaultLargeText};
    case 10: return {"Credits", "Watching Staff Roll", DefaultLogoAsset, DefaultLargeText};
    case 11: return {"Customize Screen", "Changing Gear & Weapons", DefaultLogoAsset, DefaultLargeText};
    default:
        if (SwapCount < 300) {
            return {"Booting Game", "Loading...", DefaultLogoAsset, DefaultLargeText};
        }
        return {"Title Screen", "In Menus", DefaultLogoAsset, DefaultLargeText};
    }
}

} // namespace SplatPortEngine::Mods::DiscordRpc
