#include "Cafe/Vpad/VpadDetail.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {

void ShapeStick(float& X, float& Y) {
    constexpr float Deadzone = 0.10f;
    const float Len = std::sqrt(X * X + Y * Y);
    if (Len < Deadzone) {
        X = 0.0f;
        Y = 0.0f;
        return;
    }

    const float Scale = std::min(1.0f, (Len - Deadzone) / (1.0f - Deadzone)) / Len;
    X *= Scale;
    Y *= Scale;
}

#if defined(SPLATPORT_HAVE_SDL3)

static ControllerDevice Devices[2]{};
static std::mutex ControllerMutex;
static bool Initialized = false;
static int ConnectedCount = 0;

static void UpdateControllersLocked() {
    for (int Player = 0; Player < 2; ++Player) {
        if (Devices[Player].Gc && !SDL_GamepadConnected(Devices[Player].Gc)) {
            Utils::TraceLog(Utils::LogLevel::Info, "controller", "Controller detached: Player %d [%s] (instance %u)",
                            Player + 1, Devices[Player].Name, Devices[Player].InstanceId);
            SDL_CloseGamepad(Devices[Player].Gc);
            Devices[Player] = {};
        }
    }

    int NumJoysticks = 0;
    SDL_JoystickID* JoyIds = SDL_GetJoysticks(&NumJoysticks);
    std::vector<ControllerDevice> Available;

    for (int Index = 0; Index < NumJoysticks; ++Index) {
        const SDL_JoystickID JoyId = JoyIds[Index];
        char GuidStr[64]{};
        const SDL_GUID Guid = SDL_GetJoystickGUIDForID(JoyId);
        SDL_GUIDToString(Guid, GuidStr, sizeof(GuidStr));
        const char* JoyName = SDL_GetJoystickNameForID(JoyId);
        const bool IsGc = SDL_IsGamepad(JoyId);

        ControllerDevice Existing{};
        bool IsOpen = false;
        for (int Player = 0; Player < 2; ++Player) {
            if (Devices[Player].Gc && Devices[Player].InstanceId == JoyId) {
                Existing = Devices[Player];
                IsOpen = true;
                break;
            }
        }

        if (IsOpen) {
            Available.push_back(Existing);
            continue;
        }
        if (!IsGc) continue;

        SDL_Gamepad* Gc = SDL_OpenGamepad(JoyId);
        if (!Gc) continue;

        ControllerDevice Dev{};
        Dev.Gc = Gc;
        Dev.InstanceId = SDL_GetJoystickID(SDL_GetGamepadJoystick(Gc));
        const char* GcName = SDL_GetGamepadName(Gc);
        std::snprintf(Dev.Name, sizeof(Dev.Name), "%s", GcName ? GcName : (JoyName ? JoyName : "Unknown"));
        std::snprintf(Dev.GuidStr, sizeof(Dev.GuidStr), "%s", GuidStr);

        if (SDL_GamepadHasSensor(Gc, SDL_SENSOR_GYRO)) {
            SDL_SetGamepadSensorEnabled(Gc, SDL_SENSOR_GYRO, true);
            Dev.HasGyro = true;
        }
        if (SDL_GamepadHasSensor(Gc, SDL_SENSOR_ACCEL)) {
            SDL_SetGamepadSensorEnabled(Gc, SDL_SENSOR_ACCEL, true);
            Dev.HasAccel = true;
        }

        Utils::TraceLog(Utils::LogLevel::Info, "controller", "Device #%d: [%s] GUID=%s ID=%u Gyro=%s Accel=%s", Index,
                        Dev.Name, Dev.GuidStr, Dev.InstanceId, Dev.HasGyro ? "YES" : "NO", Dev.HasAccel ? "YES" : "NO");
        Available.push_back(Dev);
    }
    SDL_free(JoyIds);

    ConnectedCount = static_cast<int>(Available.size());

    // Player 1 (GamePad) always gets controller 0; Player 2 (Pro Controller) gets controller 1 when present.
    for (int Player = 0; Player < 2; ++Player) {
        if (static_cast<size_t>(Player) < Available.size()) {
            if (Devices[Player].Gc != Available[Player].Gc) {
                Devices[Player] = Available[Player];
                Utils::TraceLog(Utils::LogLevel::Info, "controller", "Assigned Player %d -> [%s] (ID %u)", Player + 1,
                                Devices[Player].Name, Devices[Player].InstanceId);
            }
        } else if (Devices[Player].Gc != nullptr) {
            Devices[Player] = {};
        }
    }

    // Close extra controllers beyond Player 2 so they are not leaked across rescans.
    for (const auto& Dev : Available) {
        if (Dev.Gc != Devices[0].Gc && Dev.Gc != Devices[1].Gc) SDL_CloseGamepad(Dev.Gc);
    }
}

void InitGameControllers() {
    std::lock_guard Lock(ControllerMutex);
    if (Initialized) return;
    Initialized = true;

    Utils::TraceLog(Utils::LogLevel::Info, "controller", "Initializing Game Controller subsystem (SDL3)");
    VpadDetail::ApplyControllerMappings();
    UpdateControllersLocked();
}

ControllerDevice* GetController(int Player) {
    if (Player < 0 || Player >= 2) return nullptr;
    return Devices[Player].Gc ? &Devices[Player] : nullptr;
}

void OnControllerDeviceAdded(int) {
    std::lock_guard Lock(ControllerMutex);
    UpdateControllersLocked();
}

void OnControllerDeviceRemoved(int) {
    std::lock_guard Lock(ControllerMutex);
    UpdateControllersLocked();
}

void CheckControllerHotplugPeriodic() {
    static auto LastPoll = std::chrono::steady_clock::now();
    const auto Now = std::chrono::steady_clock::now();
    if (Now - LastPoll > std::chrono::seconds(5)) {
        LastPoll = Now;
        std::lock_guard Lock(ControllerMutex);
        UpdateControllersLocked();
    }
}

int GetConnectedControllerCount() {
    return ConnectedCount;
}

bool RumbleController(int Player, uint16_t LowFreq, uint16_t HighFreq, uint32_t DurationMs) {
    ControllerDevice* Dev = GetController(Player);
    if (!Dev || !Dev->Gc) return false;
    return SDL_RumbleGamepad(Dev->Gc, LowFreq, HighFreq, DurationMs);
}

#else

void InitGameControllers() {}
ControllerDevice* GetController(int) {
    return nullptr;
}
void OnControllerDeviceAdded(int) {}
void OnControllerDeviceRemoved(int) {}
void CheckControllerHotplugPeriodic() {}
int GetConnectedControllerCount() {
    return 0;
}
bool RumbleController(int, uint16_t, uint16_t, uint32_t) {
    return false;
}

#endif

namespace VpadDetail {

static uint32_t LastButtons[2]{0, 0};

void LogControllerInput(int Player, uint32_t Buttons, float, float, float, float, bool, const float*) {
    if (Player < 0 || Player >= 2) return;
    if (Buttons != LastButtons[Player]) LastButtons[Player] = Buttons;
}

} // namespace VpadDetail

} // namespace SplatPortEngine::Runtime::Cafe
