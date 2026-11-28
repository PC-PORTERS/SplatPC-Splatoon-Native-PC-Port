#pragma once

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <utility>

namespace SplatPortEngine::Runtime::Hooks {

class AngleQueue {
public:
    bool Offer(float Degrees) {
        std::lock_guard Lock(Lock_);
        if (Reads_ >= StaleReads) {
            Pending_ = 0.0f;
            return false;
        }
        ++Reads_;
        Pending_ += Degrees;
        return true;
    }

    float Take() {
        std::lock_guard Lock(Lock_);
        Reads_ = 0;
        return std::exchange(Pending_, 0.0f);
    }

private:
    static constexpr int StaleReads = 4;
    std::mutex Lock_;
    float Pending_{0.0f};
    int Reads_{StaleReads};
};

class PitchAim {
public:
    float Move(float Target, float Delta) {
        std::lock_guard Lock(Lock_);
        const float Before = Share_;
        Share_ = std::clamp(Target + Share_ + Delta, -1.0f, 1.0f) - Target;
        return Share_ - Before;
    }

    float Share() {
        std::lock_guard Lock(Lock_);
        return Share_;
    }

    void Reset() {
        std::lock_guard Lock(Lock_);
        Share_ = 0.0f;
    }

private:
    std::mutex Lock_;
    float Share_{0.0f};
};

AngleQueue& MouseYawQueue();
AngleQueue& MousePitchQueue();
PitchAim& MousePitchAim();
void SetCameraFollowRate(uint8_t* Mem, bool MouseAims);

} // namespace SplatPortEngine::Runtime::Hooks
