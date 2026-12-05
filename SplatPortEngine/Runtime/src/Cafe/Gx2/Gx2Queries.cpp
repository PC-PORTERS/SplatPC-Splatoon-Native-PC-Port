#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Cafe/Gx2/Gx2QueriesDetail.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/HostTiming.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Reservations.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/RenderApi.hpp"

#include <chrono>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static void ApplyQueryBegin(CPUState* Cpu) {
    Renderer::Gx2::QueryBegin(Arg(Cpu, 0), Arg(Cpu, 1), Cpu->mem);
}

CommandFn QueryBeginCommand() {
    return ApplyQueryBegin;
}
bool QueryListCounting() {
    return true;
}

static void GX2QueryBegin(CPUState* Cpu) {
    const bool Recording = DisplayListRecording(), Listed = DisplayListOpen();
    {
        std::lock_guard Guard(QueryGenMutex());
        auto& G = QueryGenerations()[Arg(Cpu, 1)];
        if (Listed)
            G.Listed = true;
        else
            ++G.Issued;
        if (Recording && Arg(Cpu, 0) == 0u && Arg(Cpu, 1) && MemoryAccessible(Cpu->mem, Arg(Cpu, 1), 64u)) {
            const uint8_t Zero[64]{};
            WriteMemory(Cpu->mem, Arg(Cpu, 1), Zero, 64u);
        }
    }
    if (Recording) {
        DisplayListRecord(ApplyQueryBegin, Cpu);
        return;
    }
    ApplyQueryBegin(Cpu);
}

static void GX2QueryEnd(CPUState* Cpu) {
    Renderer::Gx2::QueryEnd(Arg(Cpu, 0), Arg(Cpu, 1), Cpu->mem);
}

static void GX2QueryGetOcclusionResult(CPUState* Cpu) {
    const uint32_t QueryAddr = Arg(Cpu, 0), OutAddr = Arg(Cpu, 1);
    uint64_t Samples = 0;
    if (Renderer::Gx2::IsAsyncQueueActive() && OutAddr && MemoryAccessible(Cpu->mem, OutAddr, 8u) &&
        MemoryAccessible(Cpu->mem, QueryAddr, 64u)) {
        if (ReadPublishedQuery(QueryAddr, Cpu->mem, Samples)) {
            Write64(Cpu->mem, OutAddr, Samples);
            Ret(Cpu) = 1u;
            return;
        }
        if (Renderer::Gx2::FrameInterp::IsModeEnabled() && ControlDefaults::ActiveSceneType(Cpu->mem) != 2) {
            auto State = [&]() {
                std::lock_guard Guard(QueryGenMutex());
                const auto It = QueryGenerations().find(QueryAddr);
                if (It == QueryGenerations().end() || !It->second.Listed || It->second.Issued > It->second.Executed)
                    return 0;
                if (It->second.Executed == It->second.Published) return 2;
                return (It->second.Ended && It->second.Executed == It->second.Published + 1u) ? 1 : 0;
            };
            if (State() == 1) {
                Renderer::Gx2::SetQueryWaiterCount(true);
                const auto Until = std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
                bool Exact = false;
                for (unsigned N = 0;; ++N) {
                    uint64_t Seq = 0;
                    {
                        std::lock_guard Guard(QuerySeqMutex());
                        Seq = QuerySeqValue();
                    }
                    const int Now = State();
                    if (Now == 2) {
                        Exact = ReadPublishedQuery(QueryAddr, Cpu->mem, Samples);
                        break;
                    }
                    if (Now == 0 || std::chrono::steady_clock::now() > Until) break;
                    if (N < 4096u) {
                        SpinPause();
                        continue;
                    }
                    std::unique_lock WaitLock(QuerySeqMutex());
                    QuerySeqCv().wait_for(WaitLock, std::chrono::milliseconds(1),
                                          [&] { return QuerySeqValue() != Seq; });
                }
                Renderer::Gx2::SetQueryWaiterCount(false);
                if (Exact) {
                    Write64(Cpu->mem, OutAddr, Samples);
                    Ret(Cpu) = 1u;
                    return;
                }
            }
        }
        if (ControlDefaults::ActiveSceneType(Cpu->mem) == 2) {
            std::lock_guard Guard(QueryGenMutex());
            const auto It = QueryGenerations().find(QueryAddr);
            if (It != QueryGenerations().end() && It->second.Listed && !Renderer::Gx2::IsAsyncQueueIdle()) {
                Write64(Cpu->mem, OutAddr, It->second.LastVisible ? It->second.LastVisible : 4096ull);
                Ret(Cpu) = 1u;
                return;
            }
        }
        bool NotReady = false;
        {
            std::lock_guard Guard(QueryGenMutex());
            const auto It = QueryGenerations().find(QueryAddr);
            if (It != QueryGenerations().end()) {
                const auto& G = It->second;
                if ((G.Issued > G.Executed && !Renderer::Gx2::IsAsyncQueueIdle()) || !G.Ended ||
                    G.Serial > Renderer::Gx2::GetCompletedSerial()) {
                    NotReady = true;
                }
            }
        }
        if (NotReady) {
            Write64(Cpu->mem, OutAddr, 0ull);
            Ret(Cpu) = 0u;
            return;
        }
    }

    uint32_t Result = 0;
    Renderer::Gx2::RunOnRenderThread(
        true, [&]() { Result = Renderer::Gx2::QueryResult(QueryAddr, OutAddr, Cpu->mem) ? 1u : 0u; }, ThreadCoreSlot);
    {
        std::lock_guard Guard(QueryGenMutex());
        if (const auto It = QueryGenerations().find(QueryAddr); It != QueryGenerations().end()) {
            if (It->second.Issued > It->second.Executed) It->second.Issued = It->second.Executed;
            It->second.PendingReads = 0u;
            if (Result && Read64(Cpu->mem, OutAddr)) It->second.LastVisible = Read64(Cpu->mem, OutAddr);
        }
    }
    Ret(Cpu) = Result;
}

static void GX2QueryBeginConditionalRender(CPUState* Cpu) {
    Renderer::Gx2::ConditionalBegin(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2) != 0u, Arg(Cpu, 3) != 0u, Cpu->mem);
}
static void GX2QueryEndConditionalRender(CPUState*) {
    Renderer::Gx2::ConditionalEnd();
}

void RegisterQueries(CPUState* Cpu) {
#ifdef ADDR_GX2QueryBegin
    OsRegister(Cpu, ADDR_GX2QueryBegin, Gx2Call<GX2QueryBegin, false, true, false, false>);
#endif
#ifdef ADDR_GX2QueryEnd
    OsRegister(Cpu, ADDR_GX2QueryEnd, Gx2Call<GX2QueryEnd, true, false, false, false>);
#endif
#ifdef ADDR_GX2QueryGetOcclusionResult
    OsRegister(Cpu, ADDR_GX2QueryGetOcclusionResult, Gx2Call<GX2QueryGetOcclusionResult, false, false, true, false>);
#endif
#ifdef ADDR_GX2QueryBeginConditionalRender
    OsRegister(Cpu, ADDR_GX2QueryBeginConditionalRender,
               Gx2Call<GX2QueryBeginConditionalRender, true, false, false, false>);
#endif
#ifdef ADDR_GX2QueryEndConditionalRender
    OsRegister(Cpu, ADDR_GX2QueryEndConditionalRender,
               Gx2Call<GX2QueryEndConditionalRender, true, false, false, false>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
