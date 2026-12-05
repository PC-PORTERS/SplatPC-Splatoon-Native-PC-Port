#pragma once

#include <cstdint>

namespace SplatPortEngine::Recompiler::Ir {

enum class RegKind : uint8_t {
    Gpr,
    Fpr,
    Cr,
    Lr,
    Ctr,
    Xer,
    Temp,
};

struct VReg {
    RegKind Kind{RegKind::Temp};
    uint32_t Index{0};

    bool operator==(const VReg&) const noexcept = default;

    static constexpr VReg Gpr(uint32_t N) noexcept { return {RegKind::Gpr, N}; }
    static constexpr VReg Fpr(uint32_t N) noexcept { return {RegKind::Fpr, N}; }
    static constexpr VReg Cr(uint32_t N) noexcept { return {RegKind::Cr, N}; }
    static constexpr VReg Lr() noexcept { return {RegKind::Lr, 0}; }
    static constexpr VReg Ctr() noexcept { return {RegKind::Ctr, 0}; }
    static constexpr VReg Xer() noexcept { return {RegKind::Xer, 0}; }
    static constexpr VReg Temp(uint32_t N) noexcept { return {RegKind::Temp, N}; }
};

} // namespace SplatPortEngine::Recompiler::Ir
