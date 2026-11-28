#pragma once

#include "CameraTypes.hpp"
#include "SplatModApi.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace SplatPortEngine::Mods::CinemaCamera {

struct CameraSettings {
    int CameraFov{55};
    int CameraDistance{100};
    int CameraHeight{0};
    bool CameraMotion{false};
    int SwayStrength{100};
    bool CinemaMode{false};
    int MouseSensitivity{100};
};

struct MainViewSnapshot {
    float Pos[3]{0.0f, 0.0f, 0.0f};
    float At[3]{0.0f, 0.0f, 0.0f};
    float Up[3]{0.0f, 1.0f, 0.0f};
    float FovyDeg{55.0f};
    float NearZ{0.0f};
    float FarZ{0.0f};
    uint64_t Frame{0};
};

struct CameraRuntimeState {
    std::mutex SettingsMutex;
    CameraSettings Settings;

    std::atomic<float> FovScale{1.0f};
    std::atomic<uint32_t> FovField{0};
    std::atomic<bool> FlyActive{false};
    std::atomic<float> FlyFov{55.0f};
    std::atomic<float> CamDistance{1.0f};
    std::atomic<float> CamHeight{0.0f};
    std::atomic<float> WiggleStrength{0.0f};
    std::atomic<double> WiggleTime{0.0};
    std::atomic<uint64_t> ViewClock{0};
    std::atomic<bool> SpawnWanted{false};
    std::atomic<float> MouseScale{1.0f};

    std::mutex ViewMutex;
    MainViewSnapshot View;
    MainCameraIdentity MainCameras;

    std::mutex FlyMutex;
    FlyPose FlyState;
    FlyInputState FlyInput;
    FlyPose FlySpots[3];
    FlyPose LastView;
};

const SplatModHost* GetHost();
void SetHost(const SplatModHost* HostPtr);
CameraRuntimeState& State();

void LoadSettingsFromEnv();
CameraSettings CopySettings();
void ApplySettings(const CameraSettings& Next);
void PushRequest(CameraRequestKind Kind, int Value);
std::vector<std::pair<CameraRequestKind, int>> DrainRequests();

bool IsFlyCameraActive();
void SetFlyCameraActive(bool Enable);
float GetFlyFov();
void SetFlyFov(float Degrees);
void ZoomFlyFov(float Steps);

bool IsFlySpotSaved(int Slot);
bool SaveFlySpot(int Slot);
bool GoFlySpot(int Slot);

bool IsSpawnSpotSaved(int Slot);
bool SaveSpawnSpot(int Slot);
bool SpawnAtSpot(int Slot);
bool SpawnAtCamera();
void MarkSpawnWanted();

} // namespace SplatPortEngine::Mods::CinemaCamera
