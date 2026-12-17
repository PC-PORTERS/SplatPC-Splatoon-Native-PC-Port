#pragma once

#include "Backends/Vulkan/CompileJob.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SplatPortEngine::Renderer::Vulkan {

// Worker pool where demand shader compiles preempt warm-up compiles.
class CompileQueue {
public:
    explicit CompileQueue(unsigned Workers) {
        try {
            const unsigned Count = std::max(1u, Workers);
            MaxBackgroundWorkers = std::max(1u, Count / 2u);
            for (unsigned Index = 0u; Index < Count; ++Index) {
                Threads.emplace_back([this, Index] { WorkerLoop(Index); });
            }
        } catch (...) {
            Drain();
            throw;
        }
    }

    ~CompileQueue() { Drain(); }
    CompileQueue(const CompileQueue&) = delete;
    CompileQueue& operator=(const CompileQueue&) = delete;

    template <class F> auto Post(F&& Fn, bool Background = false) {
        using ResultType = std::invoke_result_t<F>;
        auto Task = std::make_shared<std::packaged_task<ResultType()>>(std::forward<F>(Fn));
        CompileJob<ResultType> Job{Task->get_future().share(), std::make_shared<CompileWorkItem>()};
        Job.Work->Run = [Task] { (*Task)(); };
        {
            std::lock_guard Lock(Mutex);
            if (Stopping) throw std::runtime_error("shader compiler is stopping");
            if (Background)
                BackgroundQueue.push_back(Job.Work);
            else
                DemandQueue.push_back(Job.Work);
        }
        Ready.notify_one();
        return Job;
    }

    template <class T> T Get(const CompileJob<T>& Job) {
        Promote(Job, true);
        return Job.Result.get();
    }

    template <class T> void Promote(const CompileJob<T>& Job, bool Urgent = false) {
        if (!Job.Work || Job.Work->Claimed.load(std::memory_order_acquire)) return;
        if (!Urgent && Job.Work->Promoted.exchange(true, std::memory_order_acq_rel)) return;
        {
            std::lock_guard Lock(Mutex);
            if (Stopping || Job.Work->Claimed.load(std::memory_order_relaxed)) return;
            if (Urgent)
                DemandQueue.push_front(Job.Work);
            else
                DemandQueue.push_back(Job.Work);
        }
        Ready.notify_one();
    }

    void Drain() {
        {
            std::lock_guard Lock(Mutex);
            Stopping = true;
        }
        Ready.notify_all();
        for (auto& Thread : Threads) {
            if (Thread.joinable()) Thread.join();
        }
        Threads.clear();
    }

private:
    bool CanDequeueLocked() const {
        if (!DemandQueue.empty()) return true;
        if (!BackgroundQueue.empty() && (Stopping || ActiveBackground < MaxBackgroundWorkers)) return true;
        return Stopping && DemandQueue.empty() && BackgroundQueue.empty();
    }

    bool TryPopWork(std::shared_ptr<CompileWorkItem>& OutWork, bool& OutIsBg) {
        OutIsBg = false;
        std::unique_lock Lock(Mutex);
        Ready.wait(Lock, [this] { return CanDequeueLocked(); });
        if (!DemandQueue.empty()) {
            OutWork = std::move(DemandQueue.front());
            DemandQueue.pop_front();
            return true;
        }
        if (!BackgroundQueue.empty()) {
            OutWork = std::move(BackgroundQueue.front());
            BackgroundQueue.pop_front();
            OutIsBg = true;
            ++ActiveBackground;
            return true;
        }
        return false;
    }

    void WorkerLoop(unsigned WorkerIndex) {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(),
                          WorkerIndex == 0u ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
#else
        (void)WorkerIndex;
#endif
        while (true) {
            std::shared_ptr<CompileWorkItem> Work;
            bool IsBg = false;
            if (!TryPopWork(Work, IsBg)) return;
            if (Work && !Work->Claimed.exchange(true, std::memory_order_acq_rel)) Work->Run();
            if (IsBg) {
                std::lock_guard Lock(Mutex);
                --ActiveBackground;
                Ready.notify_one();
            }
        }
    }

    std::mutex Mutex;
    std::condition_variable Ready;
    std::deque<std::shared_ptr<CompileWorkItem>> DemandQueue;
    std::deque<std::shared_ptr<CompileWorkItem>> BackgroundQueue;
    std::vector<std::thread> Threads;
    unsigned MaxBackgroundWorkers{1};
    unsigned ActiveBackground{0};
    bool Stopping{false};
};

} // namespace SplatPortEngine::Renderer::Vulkan
