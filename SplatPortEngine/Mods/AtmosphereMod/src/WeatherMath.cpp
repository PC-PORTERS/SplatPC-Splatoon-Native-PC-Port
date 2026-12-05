#include "WeatherMath.hpp"
#include "Utils/Binary.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

double CloudClock::Advance(double Now, int SpeedPercent) {
    if (!std::isfinite(Now)) return Seconds;
    const double Step = Now - Last;
    if (Last >= 0.0 && Step > 0.0 && Step < 2.0) {
        Seconds += Step * std::clamp(SpeedPercent, 0, 400) * 0.01;
    }
    Last = Now;
    return Seconds;
}

bool SceneColorExtent(uint32_t Width, uint32_t Height, bool Plaza) {
    return Width >= (Plaza ? 1000u : 640u) && Height >= (Plaza ? 600u : 360u);
}

bool MatchingSceneAspect(uint32_t Width, uint32_t Height, uint32_t DepthWidth, uint32_t DepthHeight) {
    return Width && Height && DepthWidth && DepthHeight &&
           std::abs(static_cast<double>(DepthWidth) * Height - static_cast<double>(DepthHeight) * Width) <=
               0.02 * static_cast<double>(Width) * DepthHeight;
}

uint64_t MeshHash(const void* Bytes, size_t Size) {
    return Utils::Fnv1a64Inline(Bytes, Size);
}

bool IsSkyMesh(uint64_t Hash, uint32_t Bytes, uint32_t Stride, uint32_t Count) {
    return Hash == 0x821FD18E81E01923ull && Bytes == 7024 && Stride == 16 && Count == 2280;
}

float CumulusCoverage(int Percent, bool AfterRain, bool Enabled) {
    if (!Enabled) return 0.0f;
    if (Percent < 0) return AfterRain ? 0.9f : 0.55f;
    return std::clamp(Percent, 0, 100) * 0.01f;
}

bool LookAtCamera(const float* Pos, const float* At, const float* Up, float FovyDeg, float NearZ, float FarZ,
                  float Aspect, CameraState& Out) {
    if (!Pos || !At || !Up || !std::isfinite(FovyDeg) || !std::isfinite(NearZ) || !std::isfinite(FarZ) ||
        !std::isfinite(Aspect) || FovyDeg < 5.0f || FovyDeg > 175.0f || NearZ <= 0.01f || FarZ <= NearZ ||
        FarZ > 1e7f || Aspect < 0.1f || Aspect > 10.0f) {
        return false;
    }

    for (unsigned Index = 0; Index < 3; ++Index) {
        for (float Val : {Pos[Index], At[Index], Up[Index]}) {
            if (!std::isfinite(Val) || std::abs(Val) > 1e7f) return false;
        }
    }

    std::array<float, 3> Back{Pos[0] - At[0], Pos[1] - At[1], Pos[2] - At[2]};
    if (!Utils::Normalize3(Back.data())) return false;

    std::array<float, 3> Right = Utils::Cross3(Up, Back.data());
    if (!Utils::Normalize3(Right.data())) return false;

    const std::array<float, 3> Vertical = Utils::Cross3(Back.data(), Right.data());
    CameraState Result{};
    for (unsigned Index = 0; Index < 3; ++Index) {
        Result.InverseView[Index * 4] = Right[Index];
        Result.InverseView[Index * 4 + 1] = Vertical[Index];
        Result.InverseView[Index * 4 + 2] = Back[Index];
        Result.InverseView[Index * 4 + 3] = Pos[Index];
    }
    const float TanHalf = std::tan(Utils::DegToRad(FovyDeg * 0.5f));
    Result.Projection = {1.0f / (TanHalf * Aspect), 1.0f / TanHalf, NearZ, FarZ};
    Out = Result;
    return true;
}

bool DecodeCamera(const void* Bytes, size_t Size, CameraState& Out) {
    if (!Bytes || Size < 176) return false;
    float Floats[44]{};
    std::memcpy(Floats, Bytes, sizeof(Floats));
    for (float Val : Floats) {
        if (!std::isfinite(Val) || std::abs(Val) > 1e7f) return false;
    }

    for (unsigned Row = 0; Row < 3; ++Row) {
        for (unsigned Col = 0; Col < 3; ++Col) {
            float Dot = 0.0f;
            for (unsigned K = 0; K < 3; ++K) Dot += Floats[16 + Row * 4 + K] * Floats[28 + K * 4 + Col];
            if (std::abs(Dot - (Row == Col ? 1.0f : 0.0f)) > 0.003f) return false;
        }
    }

    for (unsigned Row = 0; Row < 3; ++Row) {
        float Sum = Floats[19 + Row * 4];
        for (unsigned K = 0; K < 3; ++K) Sum += Floats[16 + Row * 4 + K] * Floats[31 + K * 4];
        if (std::abs(Sum) > 0.05f) return false;
    }

    float ScaleX = 0.0f;
    float ScaleY = 0.0f;
    for (unsigned K = 0; K < 3; ++K) {
        ScaleX += Floats[K] * Floats[16 + K];
        ScaleY += Floats[4 + K] * Floats[20 + K];
    }
    if (ScaleX < 0.1f || ScaleX > 10.0f || ScaleY < 0.1f || ScaleY > 10.0f || Floats[40] <= 0.01f ||
        Floats[41] < 100.0f) {
        return false;
    }

    for (unsigned K = 0; K < 3; ++K) {
        if (std::abs(Floats[12 + K] + Floats[24 + K]) > 0.003f) return false;
    }

    std::copy_n(Floats + 28, 12, Out.InverseView.begin());
    Out.Projection = {ScaleX, ScaleY, Floats[40], Floats[40] + Floats[41]};
    return true;
}

double DayHour(int Minutes, bool Cycle, int DurationMinutes, double Seconds) {
    const double Hour =
        Minutes / 60.0 + (Cycle ? std::max(0.0, Seconds) * 24.0 / (std::max(1, DurationMinutes) * 60.0) : 0.0);
    return Hour - std::floor(Hour / 24.0) * 24.0;
}

std::array<float, 3> SunDirectionAtHour(double Hour) {
    const double Angle = (Hour - 6.0) * 6.283185307179586 / 24.0;
    const double X = 0.25 * std::sin(Angle);
    const double Y = 0.9 * std::sin(Angle);
    const double Z = std::cos(Angle);
    const double Len = std::sqrt(X * X + Y * Y + Z * Z);
    return {static_cast<float>(X / Len), static_cast<float>(Y / Len), static_cast<float>(Z / Len)};
}

bool FindCameraFromBlocks(const uint8_t* Mem, const uint32_t* Addrs, const uint32_t* Sizes, CameraState& Out) {
    if (!Mem || !Addrs || !Sizes) return false;
    struct CamBankMemo {
        const uint8_t* Mem{nullptr};
        uint32_t Addr{0};
        uint32_t Size{0};
        bool Matched{false};
        bool Valid{false};
        std::array<uint8_t, 176> Bytes{};
        CameraState Cam{};
    };
    static thread_local std::array<CamBankMemo, 16> BankCache{};
    static int LastBank = 1;
    auto TryBank = [&](int Bank) {
        const uint32_t Addr = Addrs[Bank];
        const uint32_t Size = Sizes[Bank];
        if (Size < 176u || Addr == 0u || (uint64_t(Addr) + 176u) > 0x50000000ull) return false;
        auto& M = BankCache[Bank];
        const uint8_t* Ptr = Mem + Addr;
        if (M.Valid && M.Mem == Mem && M.Addr == Addr && M.Size == Size &&
            std::memcmp(M.Bytes.data(), Ptr, 176u) == 0) {
            if (M.Matched) Out = M.Cam;
            return M.Matched;
        }
        M.Mem = Mem;
        M.Addr = Addr;
        M.Size = Size;
        std::memcpy(M.Bytes.data(), Ptr, 176u);
        M.Valid = true;
        M.Matched = DecodeCamera(Ptr, 176u, M.Cam);
        if (M.Matched) Out = M.Cam;
        return M.Matched;
    };
    if (TryBank(LastBank)) return true;
    for (int I = 0; I < 16; ++I) {
        if (I != LastBank && TryBank(I)) {
            LastBank = I;
            return true;
        }
    }
    return false;
}

void ApplyCameraDepthRange(CameraState& Camera, float MinZ, float MaxZ, uint32_t DepthFunc) {
    const float Lo = std::min(MinZ, MaxZ);
    const float Hi = std::max(MinZ, MaxZ);
    // VK_COMPARE_OP_GREATER = 4, VK_COMPARE_OP_GREATER_OR_EQUAL = 6; LESS = 1, LEQUAL = 3.
    if (DepthFunc == 4u || DepthFunc == 6u) {
        Camera.DepthRange = {Hi, Lo};
    } else if (DepthFunc == 1u || DepthFunc == 3u) {
        Camera.DepthRange = {Lo, Hi};
    } else {
        Camera.DepthRange = {MinZ, MaxZ};
    }
}

} // namespace SplatPortEngine::Mods::Atmosphere
