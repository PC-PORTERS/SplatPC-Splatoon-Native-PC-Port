#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace SplatPortEngine::Utils {

// Periodically logs progress, percentage, elapsed time, and smoothed ETA via Utils::TraceLog.
class ProgressReporter {
public:
    using DetailCallback = std::function<std::string()>;

    ProgressReporter(const char* Tag, const char* Label, const std::atomic<size_t>& Current, size_t Total,
                     std::chrono::milliseconds Interval = std::chrono::seconds(2), DetailCallback DetailFn = {});
    ~ProgressReporter();

    ProgressReporter(const ProgressReporter&) = delete;
    ProgressReporter& operator=(const ProgressReporter&) = delete;

    void Stop();

private:
    void Run();
    void Report(bool FinalCall);

    const char* Tag{nullptr};
    const char* Label{nullptr};
    const std::atomic<size_t>& Current;
    size_t Total{0};
    std::chrono::milliseconds Interval;
    DetailCallback DetailFn;
    std::chrono::steady_clock::time_point Start;
    std::chrono::steady_clock::time_point LastTime;
    size_t LastDone{0};
    size_t LastReported{~size_t(0)};
    double SmoothedRate{0.0};
    std::mutex Mutex;
    std::condition_variable Cv;
    bool Stopped{false};
    std::thread WorkerThread;
};

} // namespace SplatPortEngine::Utils
