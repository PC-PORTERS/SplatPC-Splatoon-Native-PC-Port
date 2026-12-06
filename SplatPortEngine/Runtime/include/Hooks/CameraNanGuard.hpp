#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace SplatPortEngine::Runtime::Hooks {

inline constexpr std::array<std::pair<uint32_t, uint32_t>, 4> CameraNanRanges{{
    {0x30u, 0x64u},
    {0xACu, 0xC8u},
    {0x140u, 0x154u},
    {0x16Cu, 0x184u},
}};
inline constexpr uint32_t CameraBackPointer = 0x00u;
inline constexpr uint32_t CameraRampOffset = 0x168u;
inline constexpr uint32_t CameraRampInit = 0u;

constexpr uint32_t CameraGuardWordCount() {
    uint32_t N = 0;
    for (const auto& [Begin, End] : CameraNanRanges) N += (End - Begin) / 4u;
    return N;
}

constexpr bool FiniteFloatBits(uint32_t Bits) {
    return (Bits & 0x7F800000u) != 0x7F800000u;
}

struct CameraSlot {
    uint32_t Camera{0};
    uint32_t Owner{0};
    bool Valid{false};
    uint64_t Used{0};
    std::array<uint32_t, CameraGuardWordCount()> Words{};
};

class CameraNanGuard {
public:
    template <class Mem> uint32_t Update(Mem& Access, uint32_t Camera) {
        CameraSlot& Slot = SlotFor(Camera, Access.Read32(Camera + CameraBackPointer));
        std::array<uint32_t, CameraGuardWordCount()> Now{};
        bool Finite = true;
        uint32_t I = 0;
        for (const auto& [Begin, End] : CameraNanRanges) {
            for (uint32_t Off = Begin; Off < End; Off += 4u, ++I) {
                Now[I] = Access.Read32(Camera + Off);
                Finite = Finite && FiniteFloatBits(Now[I]);
            }
        }
        if (Finite) {
            Slot.Words = Now;
            Slot.Valid = true;
            return 0u;
        }
        if (!Slot.Valid) return 0u;
        uint32_t Repaired = 0;
        I = 0;
        for (const auto& [Begin, End] : CameraNanRanges) {
            for (uint32_t Off = Begin; Off < End; Off += 4u, ++I) {
                if (!FiniteFloatBits(Now[I])) {
                    Access.Write32(Camera + Off, Slot.Words[I]);
                    ++Repaired;
                }
            }
        }
        Access.Write32(Camera + CameraRampOffset, CameraRampInit);
        return Repaired;
    }

private:
    CameraSlot& SlotFor(uint32_t Camera, uint32_t Owner) {
        ++Clock_;
        CameraSlot* Oldest = &Slots_[0];
        for (auto& S : Slots_) {
            if (S.Camera == Camera && S.Owner == Owner) {
                S.Used = Clock_;
                return S;
            }
            if (S.Used < Oldest->Used) Oldest = &S;
        }
        *Oldest = CameraSlot{Camera, Owner, false, Clock_, {}};
        return *Oldest;
    }

    std::array<CameraSlot, 16> Slots_{};
    uint64_t Clock_{0};
};

} // namespace SplatPortEngine::Runtime::Hooks
