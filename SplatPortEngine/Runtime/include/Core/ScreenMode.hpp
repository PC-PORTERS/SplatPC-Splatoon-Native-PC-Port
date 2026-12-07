#pragma once

#include <atomic>
#include <cstdint>

namespace SplatPortEngine::Runtime {

enum class ScreenMode : int {
    Tv = 0,
    Gamepad = 1,
};

struct TouchState {
    bool Touched{false};
    uint16_t X{0};
    uint16_t Y{0};
};

inline std::atomic<ScreenMode> CurrentScreenMode{ScreenMode::Tv};
inline TouchState CurrentTouchState{};

} // namespace SplatPortEngine::Runtime
