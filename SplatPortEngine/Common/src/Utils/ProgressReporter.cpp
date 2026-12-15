#include "Utils/ProgressReporter.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <utility>

namespace SplatPortEngine::Utils {

ProgressReporter::ProgressReporter(const char* InTag, const char* InLabel, const std::atomic<size_t>& InCurrent,
                                   size_t InTotal, std::chrono::milliseconds InInterval, DetailCallback InDetailFn)
    : Tag(InTag), Label(InLabel), Current(InCurrent), Total(InTotal), Interval(InInterval),
      DetailFn(std::move(InDetailFn)), Start(std::chrono::steady_clock::now()), LastTime(Start) {
    if (Total > 0u) WorkerThread = std::thread([this] { Run(); });
}

ProgressReporter::~ProgressReporter() {
    Stop();
}

void ProgressReporter::Stop() {
    {
        std::lock_guard Lock(Mutex);
        if (Stopped) return;
        Stopped = true;
    }
    Cv.notify_all();
    if (WorkerThread.joinable()) WorkerThread.join();
}

void ProgressReporter::Run() {
    std::unique_lock Lock(Mutex);
    while (!Stopped) {
        if (Cv.wait_for(Lock, Interval, [this] { return Stopped; })) break;
        Lock.unlock();
        Report(false);
        Lock.lock();
    }
    Lock.unlock();
    Report(true);
}

void ProgressReporter::Report(bool FinalCall) {
    const auto Now = std::chrono::steady_clock::now();
    const size_t Done = std::min(Current.load(std::memory_order_relaxed), Total);
    if (FinalCall && Done == LastReported) return;
    LastReported = Done;

    const double Elapsed = std::chrono::duration<double>(Now - Start).count();
    const double Dt = std::chrono::duration<double>(Now - LastTime).count();
    if (Dt > 0.05 && Done > LastDone) {
        const double InstRate = double(Done - LastDone) / Dt;
        SmoothedRate = (SmoothedRate <= 0.0 || InstRate < SmoothedRate * 0.25)
                           ? InstRate
                           : (0.35 * InstRate + 0.65 * SmoothedRate);
        LastDone = Done;
        LastTime = Now;
    }

    const double Pct = Total > 0u ? (100.0 * double(Done) / double(Total)) : 100.0;
    const std::string Detail = DetailFn ? DetailFn() : std::string{};
    const bool HasEta = !FinalCall && Done < Total && SmoothedRate > 0.0;

    if (!Detail.empty()) {
        if (HasEta) {
            const double Eta = double(Total - Done) / SmoothedRate;
            TraceLog(LogLevel::Info, Tag, "%s: %.1f%% (%s) | elapsed %.0fs | ETA %.0fs", Label, Pct, Detail.c_str(),
                     Elapsed, Eta);
        } else {
            TraceLog(LogLevel::Info, Tag, "%s: %.1f%% (%s) | elapsed %.1fs", Label, Pct, Detail.c_str(), Elapsed);
        }
        return;
    }

    if (HasEta) {
        const double Eta = double(Total - Done) / SmoothedRate;
        TraceLog(LogLevel::Info, Tag, "%s: %zu/%zu (%.1f%%) | elapsed %.0fs | ETA %.0fs", Label, Done, Total, Pct,
                 Elapsed, Eta);
    } else {
        TraceLog(LogLevel::Info, Tag, "%s: %zu/%zu (%.1f%%) | elapsed %.1fs", Label, Done, Total, Pct, Elapsed);
    }
}

} // namespace SplatPortEngine::Utils
