#include "Core/Gx2/DetileBandPool.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2::Detail {

namespace BandStorage {

struct PoolState {
    std::mutex RunMutex;
    std::mutex Mutex;
    std::condition_variable ReadyCv;
    std::condition_variable DoneCv;
    std::vector<std::thread> Threads;
    const std::function<void(unsigned)>* ActiveFn{nullptr};
    unsigned BandCount{0u};
    unsigned NextBand{0u};
    unsigned Remaining{0u};
    uint64_t Generation{0u};
    bool ExitRequested{false};
};

PoolState& State() {
    static auto* Instance = new PoolState();
    return *Instance;
}

void ExecuteWork(PoolState& S) {
    while (true) {
        const std::function<void(unsigned)>* Fn{nullptr};
        unsigned Band{0u};
        {
            std::lock_guard Lock(S.Mutex);
            if (!S.ActiveFn || S.NextBand >= S.BandCount) return;
            Fn = S.ActiveFn;
            Band = S.NextBand++;
        }
        (*Fn)(Band);
        std::lock_guard Lock(S.Mutex);
        if (--S.Remaining == 0u) S.DoneCv.notify_all();
    }
}

void WorkerLoop(PoolState* S) {
    uint64_t Seen = 0u;
    while (true) {
        {
            std::unique_lock Lock(S->Mutex);
            S->ReadyCv.wait(Lock, [S, Seen] { return S->ExitRequested || S->Generation != Seen; });
            if (S->ExitRequested) return;
            Seen = S->Generation;
        }
        ExecuteWork(*S);
    }
}

} // namespace BandStorage

DetileBandPool& DetileBandPool::Instance() {
    static DetileBandPool Pool;
    static const bool Initialized = [] {
        auto& S = BandStorage::State();
        unsigned Count = 3u;
        std::string Val = Utils::GetEnv("SPLAT_DETILE_WORKERS");
        if (Val.empty()) Val = Utils::GetEnv("SPLATPORT_DETILE_WORKERS");
        if (!Val.empty()) Count = static_cast<unsigned>(std::strtoul(Val.c_str(), nullptr, 10));
        const unsigned Cores = std::thread::hardware_concurrency();
        Count = (Cores > 1u) ? std::min(Count, Cores - 1u) : 0u;
        for (unsigned Index = 0u; Index < Count; ++Index) {
            S.Threads.emplace_back([Ptr = &S] { BandStorage::WorkerLoop(Ptr); });
        }
        return true;
    }();
    (void)Initialized;
    return Pool;
}

unsigned DetileBandPool::Workers() const {
    return static_cast<unsigned>(BandStorage::State().Threads.size());
}

void DetileBandPool::Run(unsigned Bands, const std::function<void(unsigned)>& Fn) {
    auto& S = BandStorage::State();
    std::lock_guard RunGuard(S.RunMutex);
    {
        std::lock_guard Lock(S.Mutex);
        S.ActiveFn = &Fn;
        S.BandCount = Bands;
        S.NextBand = 0u;
        S.Remaining = Bands;
        ++S.Generation;
    }
    S.ReadyCv.notify_all();
    BandStorage::ExecuteWork(S);
    std::unique_lock Lock(S.Mutex);
    S.DoneCv.wait(Lock, [&S] { return S.Remaining == 0u; });
    S.ActiveFn = nullptr;
}

} // namespace SplatPortEngine::Renderer::Gx2::Detail
