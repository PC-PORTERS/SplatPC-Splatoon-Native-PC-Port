#include "Runtime/Gx2/FrameInterpDetail.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Ui/DisplaySettings.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Gx2::FrameInterp {

static void PresentMidNow() {
    auto& S = Detail::InterpState();
    if (!S.Mid) return;
    S.Mid = false;
    if (S.PresentMid) S.PresentMid();
}

static void PresentHeldNow() {
    auto& S = Detail::InterpState();
    PresentMidNow();
    if (!S.Held) return;
    S.Held = false;
    if (S.PresentHeld) S.PresentHeld();
}

bool OnFrameComplete(unsigned ScanIndex) {
    auto& S = Detail::InterpState();
    const uint64_t Now = Detail::NowNs();
    if (S.LastCompleteNs) {
        const double Interval = double(Now - S.LastCompleteNs);
        if (Interval > 4e6 && Interval < 50e6) S.IntervalNs = S.IntervalNs * 0.9 + Interval * 0.1;
    }
    S.LastCompleteIntervalNs = S.LastCompleteNs ? double(Now - S.LastCompleteNs) : 0.0;
    S.LastCompleteNs = Now;
    PresentHeldNow();
    S.FrameBusyNs = 0;

    bool Replay =
        IsCapturing() && !S.FrameBroken && !S.Last->Units.empty() && !S.Cur->Units.empty() && !S.CapturedWorks.empty();

    constexpr double LogicFrameNs = 1e9 * 1001.0 / 60000.0;
    if (S.LastCompleteIntervalNs > 0.0 && S.LastCompleteIntervalNs < 100e6) {
        const double Sample = std::min(S.LastCompleteIntervalNs, LogicFrameNs * 1.5);
        S.GameIntervalNs = S.GameIntervalNs ? S.GameIntervalNs * 0.85 + Sample * 0.15 : Sample;
    }

    S.SlowFrames = S.GameIntervalNs > LogicFrameNs * 1.03 ? S.SlowFrames + 1 : 0;
    if (S.SlowFrames > 20)
        S.Ratio = std::max(0.0, S.Ratio - 0.05);
    else if (S.GameIntervalNs < LogicFrameNs * 1.01)
        S.Ratio = std::min(1.0, S.Ratio + 0.05);

    if (S.LastCompleteIntervalNs > LogicFrameNs * 3.0)
        S.AfterHitch = 10;
    else if (S.AfterHitch > 0)
        --S.AfterHitch;
    if (S.AfterHitch > 0) Replay = false;

    const uint32_t Draws = S.FrameDraws.exchange(0, std::memory_order_relaxed);
    if (Draws < 300)
        S.AfterLoad = 60;
    else if (S.AfterLoad > 0)
        --S.AfterLoad;
    if (S.AfterLoad > 0) Replay = false;

    const bool Want180 = Ui::GetDisplayConfig().Fps180 && !IsPlazaMode();
    const unsigned WantedCount = Want180 ? 2u : 1u;
    S.ReplayCount = WantedCount;
    if (Replay) {
        S.Credit = std::min(double(WantedCount), S.Credit + S.Ratio * WantedCount);
        if (S.Credit >= 1.0) {
            S.ReplayCount = static_cast<unsigned>(S.Credit);
            S.Credit -= S.ReplayCount;
        } else {
            Replay = false;
        }
    }

    if (!Replay) {
        S.CapturedWorks.clear();
        if (IsCapturing()) {
            Detail::RotateInterpFrame();
        } else {
            S.Cur->Clear();
            S.Last->Clear();
            S.Occurrences.clear();
            S.CurUnitIndex = UINT32_MAX;
            S.FrameBroken = false;
        }
        return false;
    }

    if (S.Hold) S.Hold(ScanIndex);
    S.ScanIndex = ScanIndex;
    S.ReplayWorks.swap(S.CapturedWorks);
    S.CapturedWorks.clear();
    S.PendingReplay = true;
    return true;
}

void Service() {
    auto& S = Detail::InterpState();
    if (S.PendingReplay) {
        S.PendingReplay = false;
        S.Replaying = true;
        S.BlendedMatrices = 0;
        S.JumpedMatrices = 0;

        bool Ok = true;
        auto CutTriggered = [&S] {
            const uint32_t Total = S.BlendedMatrices + S.JumpedMatrices;
            return Total >= 20 && S.JumpedMatrices * 4 > Total;
        };

        for (unsigned Pass = 0; Pass < S.ReplayCount; ++Pass) {
            if (Pass == 1 && CutTriggered()) break;
            if (Pass == 1) {
                S.Replaying = false;
                if (S.PresentScan) S.PresentScan(S.ScanIndex);
                S.Replaying = true;
            }
            S.BlendT = float(Pass + 1) / float(S.ReplayCount + 1);
            S.Occurrences.clear();
            unsigned N = 0;
            for (const auto& Work : S.ReplayWorks) {
                Work->Run();
                if ((++N & 31u) == 0 && S.PollQueries) S.PollQueries();
            }
        }

        S.BlendT = 0.5f;
        if (CutTriggered()) Ok = false;
        S.Replaying = false;
        S.ReplayCur = nullptr;
        S.ReplayPrev = nullptr;
        S.ReplayWorks.clear();

        if (Ok && S.ReplayCount == 2 && S.KeepMid)
            S.KeepMid(S.ScanIndex);
        else if (Ok && S.PresentScan)
            S.PresentScan(S.ScanIndex);

        const uint64_t StepNs = static_cast<uint64_t>(S.IntervalNs / double(S.ReplayCount + 1));
        S.Mid = Ok && S.ReplayCount == 2;
        S.MidDueNs = Detail::NowNs() + StepNs;
        S.Held = true;
        S.HeldDueNs = Detail::NowNs() + StepNs * (S.Mid ? 2u : 1u);
        Detail::RotateInterpFrame();
    }

    const uint64_t Now = Detail::NowNs();
    if (S.Mid && Now >= S.MidDueNs) PresentMidNow();
    if (S.Held && Now >= S.HeldDueNs) PresentHeldNow();
}

uint64_t DeadlineNs() {
    const auto& S = Detail::InterpState();
    return S.PendingReplay ? 1 : (S.Mid ? S.MidDueNs : (S.Held ? S.HeldDueNs : 0));
}

} // namespace SplatPortEngine::Renderer::Gx2::FrameInterp
