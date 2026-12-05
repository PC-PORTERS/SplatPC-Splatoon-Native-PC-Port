#include "CameraState.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

namespace SplatPortEngine::Mods::CinemaCamera {

static const SplatModHost* GHost = nullptr;
static CameraRuntimeState GState;
static std::mutex GRequestMutex;
static std::vector<std::pair<CameraRequestKind, int>> GRequests;

static bool IsOnlineMode() {
    return GHost && GHost->is_online_mode && GHost->is_online_mode();
}

const SplatModHost* GetHost() {
    return GHost;
}

void SetHost(const SplatModHost* HostPtr) {
    GHost = HostPtr;
}

CameraRuntimeState& State() {
    return GState;
}

void LoadSettingsFromEnv() {
    CameraSettings Loaded;
    if (const std::string V = Utils::GetEnv("SPLATPORT_CAMERA_FOV"); !V.empty()) {
        Loaded.CameraFov = std::clamp(std::atoi(V.c_str()), 40, 90);
    }
    if (const std::string V = Utils::GetEnv("SPLATPORT_CAMERA_DISTANCE"); !V.empty()) {
        Loaded.CameraDistance = std::clamp(std::atoi(V.c_str()), 50, 250);
    }
    if (const std::string V = Utils::GetEnv("SPLATPORT_CAMERA_HEIGHT"); !V.empty()) {
        Loaded.CameraHeight = std::clamp(std::atoi(V.c_str()), -20, 60);
    }
    if (const std::string V = Utils::GetEnv("SPLATPORT_CINEMA"); !V.empty() && V[0] == '1') {
        Loaded.CinemaMode = true;
    }

    ApplySettings(Loaded);
    if (Loaded.CinemaMode) SetFlyCameraActive(true);
}

CameraSettings CopySettings() {
    std::lock_guard Lock(GState.SettingsMutex);
    return GState.Settings;
}

void ApplySettings(const CameraSettings& Next) {
    bool CinemaChanged = false;
    {
        std::lock_guard Lock(GState.SettingsMutex);
        CinemaChanged = (GState.Settings.CinemaMode != Next.CinemaMode);
        GState.Settings = Next;
    }

    GState.MouseScale.store(static_cast<float>(std::clamp(Next.MouseSensitivity, 25, 400)) / 100.0f,
                            std::memory_order_relaxed);
    if (CinemaChanged && GHost && GHost->set_suppress_cinema_hud) {
        GHost->set_suppress_cinema_hud(Next.CinemaMode);
    }
}

void PushRequest(CameraRequestKind Kind, int Value) {
    std::lock_guard Lock(GRequestMutex);
    if (GRequests.size() < 32u) GRequests.emplace_back(Kind, Value);
}

std::vector<std::pair<CameraRequestKind, int>> DrainRequests() {
    std::vector<std::pair<CameraRequestKind, int>> Pending;
    std::lock_guard Lock(GRequestMutex);
    Pending.swap(GRequests);
    return Pending;
}

bool IsFlyCameraActive() {
    return GState.FlyActive.load(std::memory_order_relaxed) && !IsOnlineMode();
}

void SetFlyCameraActive(bool Enable) {
    const bool Active = Enable && !IsOnlineMode();
    GState.FlyActive.store(Active, std::memory_order_relaxed);
    if (GHost && GHost->set_relative_mouse_in_gamepad) {
        GHost->set_relative_mouse_in_gamepad(Active);
    }
}

float GetFlyFov() {
    return GState.FlyFov.load(std::memory_order_relaxed);
}

void SetFlyFov(float Degrees) {
    GState.FlyFov.store(std::clamp(Degrees, 15.0f, 110.0f), std::memory_order_relaxed);
}

void ZoomFlyFov(float Steps) {
    SetFlyFov(GetFlyFov() - Steps * 3.0f);
}

bool IsFlySpotSaved(int Slot) {
    if (Slot < 0 || Slot > 2) return false;
    std::lock_guard Lock(GState.FlyMutex);
    return GState.FlySpots[Slot].Started;
}

bool SaveFlySpot(int Slot) {
    if (Slot < 0 || Slot > 2 || !GState.FovField.load(std::memory_order_relaxed)) return false;
    std::lock_guard Lock(GState.FlyMutex);
    GState.FlySpots[Slot] = (IsFlyCameraActive() && GState.FlyState.Started) ? GState.FlyState : GState.LastView;
    return GState.FlySpots[Slot].Started;
}

bool GoFlySpot(int Slot) {
    if (Slot < 0 || Slot > 2) return false;
    {
        std::lock_guard Lock(GState.FlyMutex);
        if (!GState.FlySpots[Slot].Started) return false;
        GState.FlyState = GState.FlySpots[Slot];
    }
    SetFlyCameraActive(true);
    return true;
}

void MarkSpawnWanted() {
    GState.SpawnWanted.store(true, std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Mods::CinemaCamera
