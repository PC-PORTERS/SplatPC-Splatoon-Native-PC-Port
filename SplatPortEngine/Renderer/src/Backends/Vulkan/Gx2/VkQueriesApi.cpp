#include "Gx2/FrameInterp.hpp"
#include "Gx2/RenderApi.hpp"
#include "HostBridge.hpp"
#include "Backends/Vulkan/Gx2/VkQueriesDetail.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if (Renderer::Gx2::FrameInterp::IsReplaying()) return;
    if ((Type != 0u && Type != 2u) || !Address || !Internal::MemoryAccessible(Mem, Address, 64u)) return;
    auto& Q = QueryDetail::NativeQueries()[{reinterpret_cast<uintptr_t>(Mem), Address}];
    if (Q.Open) return;
    QueryDetail::CloseSegment();
    Q = NativeQuery{Mem, Address, Type, true, false, false, {}};
    if (const auto& Host = GetHostCallbacks(); Host.QueryRenderBegin) Host.QueryRenderBegin(Address, Host.User);
    const std::array<uint8_t, 64> Zero{};
    Internal::WriteGuestMemory(Mem, Address, Zero.data(), 64u);
    QueryDetail::OpenQueries().insert(&Q);
    QueryDetail::OpenSegment();
}

void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if (Renderer::Gx2::FrameInterp::IsReplaying()) return;
    NativeQuery* Q = Internal::FindQueryByAddr(Mem, Address);
    if (!Q || !Q->Open || Q->Type != Type) return;
    QueryDetail::CloseSegment();
    QueryDetail::OpenQueries().erase(Q);
    Q->Open = false;
    Q->Ended = true;
    QueryDetail::OpenSegment();

    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    if (const auto& Host = GetHostCallbacks(); Host.QueryRenderEnd) Host.QueryRenderEnd(Address, Serial, Host.User);
}

void QueryPoll() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    for (auto& [Key, Q] : QueryDetail::NativeQueries()) {
        if (Q.Ended && !Q.Published) {
            uint64_t Count = 0;
            Internal::FetchQuerySamples(Q, false, Count);
        }
    }
    auto& Deferred = QueryDetail::DeferredFreeQueries();
    if (!Deferred.empty()) {
        const uint64_t Completed = ::SplatPortEngine::Renderer::Vulkan::GetCompletedSerial();
        size_t Write = 0u;
        for (size_t I = 0u; I < Deferred.size(); ++I) {
            if (Deferred[I].Serial <= Completed) {
                QueryDetail::ReleaseQuery(Deferred[I].Query);
            } else {
                Deferred[Write++] = Deferred[I];
            }
        }
        Deferred.resize(Write);
    }
}

void QueryPollCompleted() {
    if (QueryDetail::NativeQueries().empty() || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    const uint64_t Done = ::SplatPortEngine::Renderer::Vulkan::GetCompletedSerial(),
                   Rec = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    for (auto& [Key, Q] : QueryDetail::NativeQueries()) {
        if (!Q.Ended || Q.Published) continue;
        bool Ready = true;
        for (const auto& Seg : Q.Segments) {
            if (!Seg->Ready && (Seg->Serial >= Rec || Seg->Serial > Done)) {
                Ready = false;
                break;
            }
        }
        if (Ready) {
            uint64_t Count = 0;
            Internal::FetchQuerySamples(Q, false, Count);
        }
    }
}

void QueryServiceWaiter() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    const uint64_t Rec = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    bool NeedSubmit = false;
    for (auto& [Key, Q] : QueryDetail::NativeQueries()) {
        if (!Q.Ended || Q.Published) continue;
        for (const auto& Seg : Q.Segments) {
            if (!Seg->Ready && Seg->Serial >= Rec) {
                NeedSubmit = true;
                break;
            }
        }
        if (NeedSubmit) break;
    }
    if (NeedSubmit) {
        Internal::EndRendering();
        ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
    }
    QueryPollCompleted();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
