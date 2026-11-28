#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace SplatPortEngine::Runtime::Hooks {

inline constexpr uint32_t PlayerVtable = 0x100E96F4u;
inline constexpr uint32_t PlayerBytes = 0x1180u;
inline constexpr uint32_t PlayerWordsCount = PlayerBytes / 4u;
inline constexpr uint32_t PlayerPositionOffset = 0x248u;
inline constexpr float FrameControllerLimit = 1.0e6f;

enum class FrameCheckResult { Ok, Repaired, Skip };

constexpr bool PlayerFiniteBits(uint32_t Bits) {
    return (Bits & 0x7F800000u) != 0x7F800000u;
}
constexpr bool PlayerBadFloatBits(uint32_t Bits) {
    return !PlayerFiniteBits(Bits) && Bits != 0xFFFFFFFFu;
}
constexpr bool PlayerShouldRestore(uint32_t Now, uint32_t Copy) {
    return PlayerBadFloatBits(Now) && !PlayerBadFloatBits(Copy);
}

template <class Mem> FrameCheckResult CheckAnimationFrame(Mem& Access, uint32_t Ctrl) {
    uint32_t Repaired = 0;
    for (uint32_t Off : {0x08u, 0x0Cu, 0x10u}) {
        const float V = std::bit_cast<float>(Access.Read32(Ctrl + Off));
        if (!std::isfinite(V) || std::fabs(V) > FrameControllerLimit) {
            Access.Write32(Ctrl + Off, 0u);
            ++Repaired;
        }
    }
    const float Length = std::bit_cast<float>(Access.Read32(Ctrl + 0x14u));
    const bool Looping = ((Access.Read32(Ctrl + 0x2Cu) >> 8) & 0xFFu) != 0u;
    if (Looping && !(std::isfinite(Length) && Length > 0.0f)) return FrameCheckResult::Skip;
    return Repaired ? FrameCheckResult::Repaired : FrameCheckResult::Ok;
}

struct PlayerSlot {
    uint32_t Player{0};
    bool Valid{false};
    uint64_t Used{0};
    std::array<uint32_t, PlayerWordsCount> Words{};
};

class PlayerNanGuard {
public:
    template <class Mem> uint32_t Update(Mem& Access, uint32_t Player) {
        PlayerSlot& Slot = SlotFor(Player);
        for (uint32_t I = 0; I < PlayerWordsCount; ++I) Now_[I] = Access.Read32(Player + 4u * I);
        bool Finite = true;
        for (uint32_t I = 0; I < 3u; ++I) {
            if (!PlayerFiniteBits(Now_[PlayerPositionOffset / 4u + I])) Finite = false;
        }
        if (Finite) {
            Slot.Words = Now_;
            Slot.Valid = true;
            return 0u;
        }
        if (!Slot.Valid) return 0u;
        uint32_t Repaired = 0;
        for (uint32_t I = 0; I < PlayerWordsCount; ++I) {
            if (PlayerShouldRestore(Now_[I], Slot.Words[I])) {
                Access.Write32(Player + 4u * I, Slot.Words[I]);
                ++Repaired;
            }
        }
        return Repaired;
    }

private:
    PlayerSlot& SlotFor(uint32_t Player) {
        ++Clock_;
        PlayerSlot* Oldest = &Slots_[0];
        for (auto& S : Slots_) {
            if (S.Player == Player) {
                S.Used = Clock_;
                return S;
            }
            if (S.Used < Oldest->Used) Oldest = &S;
        }
        *Oldest = PlayerSlot{Player, false, Clock_, {}};
        return *Oldest;
    }

    std::array<PlayerSlot, 16> Slots_{};
    std::array<uint32_t, PlayerWordsCount> Now_{};
    uint64_t Clock_{0};
};

} // namespace SplatPortEngine::Runtime::Hooks
