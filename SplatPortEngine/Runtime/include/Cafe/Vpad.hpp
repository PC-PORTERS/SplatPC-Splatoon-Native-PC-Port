#pragma once

#include <cstdint>

#if defined(SPLATPORT_HAVE_SDL2)
#include <SDL2/SDL.h>
#endif

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

// Host game controller state assigned to a player slot (0 = GamePad, 1 = Pro Controller).
struct ControllerDevice {
#if defined(SPLATPORT_HAVE_SDL2)
    SDL_GameController* Gc{nullptr};
    SDL_JoystickID InstanceId{-1};
    char Name[128]{};
    char GuidStr[64]{};
    bool HasGyro{false};
    bool HasAccel{false};
#endif
};

void RegisterVpad(CPUState* Cpu);

void InitGameControllers();
ControllerDevice* GetController(int Player);
void OnControllerDeviceAdded(int Which);
void OnControllerDeviceRemoved(int Which);
void CheckControllerHotplugPeriodic();
int GetConnectedControllerCount();
bool RumbleController(int Player, uint16_t LowFreq, uint16_t HighFreq, uint32_t DurationMs);
void ShapeStick(float& X, float& Y);

uint16_t TouchRawX(uint16_t ScreenX);
uint16_t TouchRawY(uint16_t ScreenY);
void CalibrateTouchPoint(uint16_t RawX, uint16_t RawY, uint16_t& OutX, uint16_t& OutY);

} // namespace SplatPortEngine::Runtime::Cafe
