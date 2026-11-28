#pragma once

#include "Cafe/Vpad.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Core/Settings.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>

namespace SplatPortEngine::Runtime::Cafe::VpadDetail {

// VPADStatus layout (big-endian, 0xAC bytes per sample).
inline constexpr uint32_t VpadStatusSize = 0xACu;
inline constexpr uint32_t VpadAccXyOffset = 0x30u;
inline constexpr uint32_t VpadTpNormalOffset = 0x52u;
inline constexpr uint32_t VpadTpFiltered1Offset = 0x5Au;
inline constexpr uint32_t VpadTpFiltered2Offset = 0x62u;
inline constexpr uint32_t VpadDirectionOffset = 0x6Cu;
inline constexpr uint32_t VpadSlideVolumeOffset = 0xA0u;
inline constexpr uint32_t VpadBatteryOffset = 0xA1u;
inline constexpr uint32_t VpadSlideVolumeExOffset = 0xA3u;

inline constexpr uint32_t VpadButtonA = 0x00008000u;
inline constexpr uint32_t VpadButtonB = 0x00004000u;
inline constexpr uint32_t VpadButtonX = 0x00002000u;
inline constexpr uint32_t VpadButtonY = 0x00001000u;
inline constexpr uint32_t VpadButtonLeft = 0x00000800u;
inline constexpr uint32_t VpadButtonRight = 0x00000400u;
inline constexpr uint32_t VpadButtonUp = 0x00000200u;
inline constexpr uint32_t VpadButtonDown = 0x00000100u;
inline constexpr uint32_t VpadButtonZl = 0x00000080u;
inline constexpr uint32_t VpadButtonZr = 0x00000040u;
inline constexpr uint32_t VpadButtonL = 0x00000020u;
inline constexpr uint32_t VpadButtonR = 0x00000010u;
inline constexpr uint32_t VpadButtonPlus = 0x00000008u;
inline constexpr uint32_t VpadButtonMinus = 0x00000004u;
inline constexpr uint32_t VpadButtonHome = 0x00000002u;
inline constexpr uint32_t VpadButtonStickR = 0x00020000u;
inline constexpr uint32_t VpadButtonStickL = 0x00040000u;

inline constexpr std::array<uint32_t, Settings::FirstMoveAction> ActionButtons{
    VpadButtonA,    VpadButtonB,    VpadButtonX,     VpadButtonY,      VpadButtonL,      VpadButtonR,
    VpadButtonZl,   VpadButtonZr,   VpadButtonPlus,  VpadButtonMinus,  VpadButtonHome,   VpadButtonUp,
    VpadButtonDown, VpadButtonLeft, VpadButtonRight, VpadButtonStickL, VpadButtonStickR,
};

inline constexpr uint32_t VpadStickREmulationDown = 0x00800000u;
inline constexpr uint32_t VpadStickREmulationUp = 0x01000000u;
inline constexpr uint32_t VpadStickREmulationRight = 0x02000000u;
inline constexpr uint32_t VpadStickREmulationLeft = 0x04000000u;
inline constexpr uint32_t VpadStickLEmulationDown = 0x08000000u;
inline constexpr uint32_t VpadStickLEmulationUp = 0x10000000u;
inline constexpr uint32_t VpadStickLEmulationRight = 0x20000000u;
inline constexpr uint32_t VpadStickLEmulationLeft = 0x40000000u;

inline constexpr uint16_t VpadTpValid = 0u;
inline constexpr uint16_t VpadTpInvalidXy = 3u;
inline constexpr float KbmMouseSensitivity = 0.005f;

// Default 12-bit GamePad touch panel calibration (matches Cemu defaults).
inline constexpr float TpOffsetX = 92.0f;
inline constexpr float TpOffsetY = 254.0f;
inline constexpr float TpRangeX = 3883.0f;
inline constexpr float TpRangeY = 3694.0f;

inline const char* EnvWithFallback(const char* Primary, const char* Legacy) {
    if (const char* Value = std::getenv(Primary); Value && *Value) return Value;
    if (const char* Value = std::getenv(Legacy); Value && *Value) return Value;
    return nullptr;
}

inline bool EnvFlagWithFallback(const char* Primary, const char* Legacy) {
    const char* Value = EnvWithFallback(Primary, Legacy);
    return Value && Value[0] == '1';
}

inline void WriteTouchData(uint8_t* Mem, uint32_t Base, uint16_t X, uint16_t Y, uint16_t Touched, uint16_t Validity) {
    Write16(Mem, Base + 0u, X);
    Write16(Mem, Base + 2u, Y);
    Write16(Mem, Base + 4u, Touched);
    Write16(Mem, Base + 6u, Validity);
}

void ApplyControllerMappings();
void LogControllerInput(int Player, uint32_t Buttons, float Lx, float Ly, float Rx, float Ry, bool HasGyro,
                        const float* Gyro);

void ApplyMotionPolicy(uint8_t* Mem);
void AccumulateMouseMotion(float DeltaYaw, float DeltaPitch);
void UpdateVpadMotion(uint8_t* Mem, uint32_t Buf, float Rx, float Ry, float Dt, const float* PhysGyro,
                      const float* PhysAccel);
float MeasureMotionSeconds();

void ApplyAutoInput(uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry);
void ApplyScriptedInput(uint8_t* Mem, uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry, bool& HasPhysGyro,
                        bool& HasPhysAccel, bool& AutoTouched, uint16_t& AutoTx, uint16_t& AutoTy);

void VPADRead(CPUState* Cpu);
void VPADSetGyroDirection(CPUState* Cpu);
void VPADGetTPCalibratedPoint(CPUState* Cpu);
void VPADControlMotor(CPUState* Cpu);
void VPADStopMotor(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe::VpadDetail
