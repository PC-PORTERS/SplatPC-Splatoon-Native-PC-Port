#include "Gx2/FrameInterp.hpp"
#include "Gx2/RenderApi.hpp"
#include "HostBridge.hpp"
#include "Runtime/Gx2/VkQueriesDetail.hpp"
#include "Vulkan/VkDevice.hpp"
#include "Vulkan/VkSync.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Gx2 {

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if (FrameInterp::IsReplaying()) return;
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
    if (FrameInterp::IsReplaying()) return;
    NativeQuery* Q = Internal::FindQueryByAddr(Mem, Address);
    if (!Q || !Q->Open || Q->Type != Type) return;
    QueryDetail::CloseSegment();
    QueryDetail::OpenQueries().erase(Q);
    Q->Open = false;
    Q->Ended = true;
    QueryDetail::OpenSegment();

    if (QueryDetail::PendingSubmitSerial() != Vulkan::GetRecordingSerial()) {
        QueryDetail::PendingSubmitCount() = 0;
        QueryDetail::PendingSubmitSerial() = Vulkan::GetRecordingSerial();
    }
    uint64_t Serial = Vulkan::GetRecordingSerial();
    if (QueryDetail::OpenQueries().empty() && ++QueryDetail::PendingSubmitCount() >= 16u) {
        Serial = Vulkan::SubmitCommands(false);
        QueryDetail::PendingSubmitCount() = 0;
    }
    if (const auto& Host = GetHostCallbacks(); Host.QueryRenderEnd) Host.QueryRenderEnd(Address, Serial, Host.User);
}

void QueryPoll() {
    if (!Vulkan::IsDeviceReady()) return;
    for (auto& [Key, Q] : QueryDetail::NativeQueries()) {
        if (Q.Ended && !Q.Published) {
            uint64_t Count = 0;
            Internal::FetchQuerySamples(Q, false, Count);
        }
    }
    auto& Deferred = QueryDetail::DeferredFreeQueries();
    if (!Deferred.empty() && Vulkan::GetCompletedSerial() + 1u >= Vulkan::GetRecordingSerial()) {
        for (uint32_t Q : Deferred) QueryDetail::ReleaseQuery(Q);
        Deferred.clear();
    }
}

void QueryPollCompleted() {
    if (QueryDetail::NativeQueries().empty() || !Vulkan::IsDeviceReady()) return;
    const uint64_t Done = Vulkan::GetCompletedSerial(), Rec = Vulkan::GetRecordingSerial();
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
    if (!Vulkan::IsDeviceReady()) return;
    const uint64_t Rec = Vulkan::GetRecordingSerial();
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
        Vulkan::SubmitCommands(false);
    }
    QueryPollCompleted();
}

} // namespace SplatPortEngine::Renderer::Gx2
