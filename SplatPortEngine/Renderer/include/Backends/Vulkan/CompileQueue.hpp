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
                Queue.push_back(Job.Work);
            else
                Queue.push_front(Job.Work);
        }
        Ready.notify_one();
        return Job;
    }

    template <class T> T Get(const CompileJob<T>& Job) {
        Promote(Job);
        return Job.Result.get();
    }

    template <class T> void Promote(const CompileJob<T>& Job) {
        {
            std::lock_guard Lock(Mutex);
            auto It = std::find(Queue.begin(), Queue.end(), Job.Work);
            if (It == Queue.end() || It == Queue.begin()) return;
            auto Work = *It;
            Queue.erase(It);
            Queue.push_front(std::move(Work));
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
    void WorkerLoop(unsigned WorkerIndex) {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(),
                          WorkerIndex == 0u ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
#else
        (void)WorkerIndex;
#endif
        while (true) {
            std::shared_ptr<CompileWorkItem> Work;
            {
                std::unique_lock Lock(Mutex);
                Ready.wait(Lock, [this] { return Stopping || !Queue.empty(); });
                if (Queue.empty()) return;
                Work = std::move(Queue.front());
                Queue.pop_front();
            }
            Work->Run();
        }
    }

    std::mutex Mutex;
    std::condition_variable Ready;
    std::deque<std::shared_ptr<CompileWorkItem>> Queue;
    std::vector<std::thread> Threads;
    bool Stopping{false};
};

} // namespace SplatPortEngine::Renderer::Vulkan
