#pragma once

#include <atomic>
#include <cstdint>

namespace SplatPortEngine::Runtime::Hooks {

inline constexpr int StaffRollSceneKind = 10;
inline constexpr uint32_t Bc1EncoderTargetFormat = 0x11Fu;
inline constexpr unsigned EncodeBurstGraceFrames = 3u;
inline constexpr unsigned EncodeBurstWaitFrames = 300u;

inline std::atomic<bool> GStaffRollEncodeSeen{false};

inline void StaffRollNoteColorBuffer(uint32_t Format) {
    if (Format == Bc1EncoderTargetFormat) GStaffRollEncodeSeen.store(true, std::memory_order_relaxed);
}

struct EncodeBurst {
    bool InScene{false};
    bool Waiting{false};
    unsigned Left{0};
    unsigned Waited{0};

    bool Update(bool Encoded, bool StaffRoll) {
        if (!StaffRoll) {
            InScene = Waiting = false;
            Left = 0;
            return false;
        }
        if (!InScene) {
            InScene = Waiting = true;
            Waited = 0;
        }
        if (Encoded) {
            Waiting = false;
            Left = EncodeBurstGraceFrames;
            return true;
        }
        if (Left) {
            --Left;
            return true;
        }
        if (Waiting && ++Waited < EncodeBurstWaitFrames) return true;
        Waiting = false;
        return false;
    }
};

bool StaffRollEncodeBurst(uint8_t* Mem);

} // namespace SplatPortEngine::Runtime::Hooks
