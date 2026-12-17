#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>

namespace SplatPortEngine::Renderer::Vulkan {

struct CompileWorkItem {
    std::function<void()> Run;
    std::atomic<bool> Claimed{false};
    std::atomic<bool> Promoted{false};
};

template <class T> struct CompileJob {
    std::shared_future<T> Result;
    std::shared_ptr<CompileWorkItem> Work;

    explicit operator bool() const { return Result.valid(); }
    bool Ready() const { return Result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
};

template <class T> class ResolvedCompileJob {
public:
    ResolvedCompileJob() = default;
    ResolvedCompileJob(CompileJob<T> Job) : Pending(std::move(Job)) {}

    bool Ready() const { return IsResolved || Pending.Ready(); }

    template <class ResolveFn> T Get(ResolveFn&& Resolve) {
        if (!IsResolved) {
            Value = Resolve(Pending);
            IsResolved = true;
        }
        return Value;
    }

    CompileJob<T> Pending{};

private:
    T Value{};
    bool IsResolved{false};
};

} // namespace SplatPortEngine::Renderer::Vulkan
