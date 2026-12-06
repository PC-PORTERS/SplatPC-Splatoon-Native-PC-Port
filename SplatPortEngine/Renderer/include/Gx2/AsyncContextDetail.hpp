#pragma once

#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderHooks.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace SplatPortEngine::Renderer::Gx2::AsyncDetail {

struct SyncTask {
    RenderTaskFn Fn{nullptr};
    void* Context{nullptr};
    std::mutex Mutex;
    std::condition_variable Cv;
    bool Done{false};
};

struct QueueEntry {
    std::unique_ptr<AsyncWork> Work;
    SyncTask* Sync{nullptr};
    void* CoreSlot{nullptr};
};

using RenderHooks::AsyncWindow;
using RenderHooks::CoreSlotHook;
using RenderHooks::FinishHook;
using RenderHooks::FlushHook;
using RenderHooks::PollQueriesHook;
using RenderHooks::ServiceQueryWaiterHook;

extern std::recursive_mutex RenderMutex;
extern std::mutex QueueMutex;
extern std::condition_variable QueueCv;
extern std::deque<QueueEntry> Queue;
extern bool StopRequested;
extern bool Started;
extern std::condition_variable StartedCv;
extern std::atomic<bool> ThreadRunning;
extern std::atomic<bool> Executing;
extern std::thread RenderThread;
extern std::thread::id RenderThreadId;
extern std::atomic<int> QueryWaiters;
extern std::atomic<uint64_t> FlushCount;
extern std::atomic<uint64_t> FinishCount;

} // namespace SplatPortEngine::Renderer::Gx2::AsyncDetail
