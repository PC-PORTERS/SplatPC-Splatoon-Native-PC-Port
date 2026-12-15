#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <type_traits>

namespace SplatPortEngine::Utils {

inline constexpr double Pi = std::numbers::pi_v<double>;
inline constexpr float PiF = std::numbers::pi_v<float>;

template <typename T> constexpr auto DegToRad(T Degrees) {
    using Float = std::conditional_t<std::is_floating_point_v<T>, T, double>;
    return static_cast<Float>(Degrees) * (std::numbers::pi_v<Float> / Float(180));
}

template <typename T> constexpr auto RadToDeg(T Radians) {
    using Float = std::conditional_t<std::is_floating_point_v<T>, T, double>;
    return static_cast<Float>(Radians) * (Float(180) / std::numbers::pi_v<Float>);
}

template <typename T> constexpr T Clamp01(T Value) {
    return std::clamp(Value, T(0), T(1));
}

template <typename T> constexpr T Lerp(T A, T B, T TVal) {
    return A + (B - A) * TVal;
}

template <typename T> constexpr T Smoothstep(T Edge0, T Edge1, T Value) {
    const T TVal = Clamp01((Value - Edge0) / (Edge1 - Edge0));
    return TVal * TVal * (T(3) - T(2) * TVal);
}

template <typename T> constexpr T Dot3(const T* A, const T* B) {
    return A[0] * B[0] + A[1] * B[1] + A[2] * B[2];
}

template <typename T> constexpr T LengthSq3(const T* V) {
    return Dot3(V, V);
}

template <typename T> inline T Length3(const T* V) {
    return std::sqrt(LengthSq3(V));
}

template <typename T> inline T Distance3(const T* A, const T* B) {
    const T Diff[3]{A[0] - B[0], A[1] - B[1], A[2] - B[2]};
    return Length3(Diff);
}

template <typename T> constexpr std::array<T, 3> Cross3(const T* A, const T* B) {
    return {A[1] * B[2] - A[2] * B[1], A[2] * B[0] - A[0] * B[2], A[0] * B[1] - A[1] * B[0]};
}

template <typename T> inline bool Normalize3(T* V, T MinLen = T(1e-6)) {
    const T Len = Length3(V);
    if (Len < MinLen) return false;
    const T Inv = T(1) / Len;
    V[0] *= Inv;
    V[1] *= Inv;
    V[2] *= Inv;
    return true;
}

template <typename T> constexpr bool IsPowerOfTwo(T Value) noexcept {
    return Value > T(0) && (Value & (Value - T(1))) == T(0);
}

inline uint32_t NextPow2(uint32_t Value) noexcept {
    return Value <= 1u ? 1u : std::bit_ceil(Value);
}

template <typename T> constexpr T AlignUp(T Value, T Align) noexcept {
    if (Align <= T(1)) return Value;
    return ((Value + Align - T(1)) / Align) * Align;
}

template <typename T> constexpr T AlignDown(T Value, T Align) noexcept {
    if (Align <= T(1)) return Value;
    return (Value / Align) * Align;
}

inline float QuantizeUnorm(float Value, uint32_t Bits) noexcept {
    if (Bits == 0u || !(Value == Value)) return Value;
    if (Bits >= 24u) return Clamp01(Value);
    const double MaxVal = static_cast<double>((1ull << Bits) - 1u);
    return static_cast<float>(std::floor(std::clamp(static_cast<double>(Value), 0.0, 1.0) * MaxVal + 0.5) / MaxVal);
}

} // namespace SplatPortEngine::Utils
