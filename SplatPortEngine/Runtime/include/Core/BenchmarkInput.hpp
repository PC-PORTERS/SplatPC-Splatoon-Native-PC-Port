#pragma once

#include <atomic>
#include <cstdint>

namespace SplatPortEngine::Runtime::Benchmark {

struct ScriptInput {
    uint32_t Frame{0};
    uint32_t Buttons{0};
    float Lx{0.0f};
    float Ly{0.0f};
    float Rx{0.0f};
    float Ry{0.0f};
    unsigned Touched{0};
    unsigned X{0};
    unsigned Y{0};
};

struct RecordedPad {
    uint32_t Buttons{0};
    float Lx{0.0f};
    float Ly{0.0f};
    float Rx{0.0f};
    float Ry{0.0f};
    unsigned Touched{0};
    unsigned X{0};
    unsigned Y{0};
    float Gyro[3]{};
    float Dt{0.0f};
};

inline std::atomic<uint32_t> FrameCounter{0};
inline std::atomic<uint32_t> CapturedFrame{0};
inline std::atomic<bool> Profiling{false};
inline std::atomic<uint32_t> GuestDraws{0};
inline std::atomic<uint32_t> FrameDraws{0};

bool QueryScriptedInput(ScriptInput& Out);

} // namespace SplatPortEngine::Runtime::Benchmark
