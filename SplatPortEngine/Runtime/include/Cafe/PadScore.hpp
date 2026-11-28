#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

// Wii U Pro Controller bitmasks (WPAD_PRO_BUTTON_* / WPAD_PRO_STICK_*).
namespace WpadProMask {
inline constexpr uint32_t DpadUp = 0x00000001u;
inline constexpr uint32_t DpadLeft = 0x00000002u;
inline constexpr uint32_t TriggerZr = 0x00000004u;
inline constexpr uint32_t BtnY = 0x00000008u;
inline constexpr uint32_t BtnB = 0x00000010u;
inline constexpr uint32_t BtnX = 0x00000020u;
inline constexpr uint32_t BtnA = 0x00000040u;
inline constexpr uint32_t TriggerZl = 0x00000080u;
inline constexpr uint32_t TriggerR = 0x00000200u;
inline constexpr uint32_t Plus = 0x00000400u;
inline constexpr uint32_t Home = 0x00000800u;
inline constexpr uint32_t Minus = 0x00001000u;
inline constexpr uint32_t TriggerL = 0x00002000u;
inline constexpr uint32_t DpadDown = 0x00004000u;
inline constexpr uint32_t DpadRight = 0x00008000u;
inline constexpr uint32_t RightStickUp = 0x00010000u;
inline constexpr uint32_t RightStickLeft = 0x00020000u;
inline constexpr uint32_t RightStickDown = 0x00040000u;
inline constexpr uint32_t RightStickRight = 0x00080000u;
inline constexpr uint32_t LeftStickUp = 0x00100000u;
inline constexpr uint32_t LeftStickLeft = 0x00200000u;
inline constexpr uint32_t LeftStickDown = 0x00400000u;
inline constexpr uint32_t LeftStickRight = 0x00800000u;
inline constexpr uint32_t StickR = 0x01000000u;
inline constexpr uint32_t StickL = 0x02000000u;
} // namespace WpadProMask

void RegisterPadScore(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
