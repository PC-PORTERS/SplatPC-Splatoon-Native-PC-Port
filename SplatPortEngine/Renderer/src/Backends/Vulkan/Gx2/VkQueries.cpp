#include "Gx2/RenderApi.hpp"
#include "HostBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkQueriesDetail.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

namespace QueryDetail {

std::vector<VkQueryPool>& QueryPools() {
    static std::vector<VkQueryPool> Pools;
    return Pools;
}
std::vector<uint32_t>& FreeQueries() {
    static std::vector<uint32_t> Free;
    return Free;
}
std::vector<DeferredFreeQuery>& DeferredFreeQueries() {
    static std::vector<DeferredFreeQuery> Deferred;
    return Deferred;
}
uint32_t& NextQuery() {
    static uint32_t V = 0;
    return V;
}
bool& QueryActive() {
    static bool V = false;
    return V;
}
uint32_t& ActiveQuery() {
    static uint32_t V = 0;
    return V;
}
std::map<std::pair<uintptr_t, uint32_t>, NativeQuery>& NativeQueries() {
    static std::map<std::pair<uintptr_t, uint32_t>, NativeQuery> Map;
    return Map;
}
std::set<NativeQuery*>& OpenQueries() {
    static std::set<NativeQuery*> Set;
    return Set;
}
std::shared_ptr<QuerySegment>& ActiveSegment() {
    static std::shared_ptr<QuerySegment> Seg;
    return Seg;
}
unsigned& PendingSubmitCount() {
    static unsigned Count = 0;
    return Count;
}
uint64_t& PendingSubmitSerial() {
    static uint64_t Serial = 0;
    return Serial;
}

VkQueryPool GetPool(uint32_t Q) {
    return QueryPools()[Q / QueriesPerPool];
}

static uint32_t AllocateQuery() {
    if (!FreeQueries().empty()) {
        const uint32_t Q = FreeQueries().back();
        FreeQueries().pop_back();
        return Q;
    }
    auto& Pools = QueryPools();
    uint32_t& Next = NextQuery();
    if ((Next / QueriesPerPool) >= Pools.size()) {
        VkQueryPoolCreateInfo Info{};
        Info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        Info.queryType = VK_QUERY_TYPE_OCCLUSION;
        Info.queryCount = QueriesPerPool;
        VkQueryPool Pool = VK_NULL_HANDLE;
        vkCreateQueryPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(), &Info, nullptr, &Pool);
        if (Pool) vkResetQueryPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(), Pool, 0, QueriesPerPool);
        Pools.push_back(Pool);
    }
    return Next++;
}

void ReleaseQuery(uint32_t Q) {
    const size_t PoolIdx = Q / QueriesPerPool;
    if (PoolIdx >= QueryPools().size() || !QueryPools()[PoolIdx]) return;
    vkResetQueryPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(), QueryPools()[PoolIdx], Q % QueriesPerPool, 1);
    FreeQueries().push_back(Q);
}

void BeginSegmentQuery(VkCommandBuffer Cb) {
    if (!ActiveSegment() || QueryActive()) return;
    const uint32_t Q = AllocateQuery();
    const VkQueryControlFlags Flags = ::SplatPortEngine::Renderer::Vulkan::GetCaps().PreciseOcclusion
                                          ? VkQueryControlFlags(VK_QUERY_CONTROL_PRECISE_BIT)
                                          : 0u;
    vkCmdBeginQuery(Cb, GetPool(Q), Q % QueriesPerPool, Flags);
    ActiveSegment()->Indices.push_back(Q);
    ActiveQuery() = Q;
    QueryActive() = true;
}

void EndSegmentQuery(VkCommandBuffer Cb) {
    if (!QueryActive()) return;
    vkCmdEndQuery(Cb, GetPool(ActiveQuery()), ActiveQuery() % QueriesPerPool);
    QueryActive() = false;
    if (ActiveSegment()) ActiveSegment()->Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
}

void CloseSegment() {
    auto& Seg = ActiveSegment();
    if (!Seg) return;
    if (Internal::IsRenderingActive()) EndSegmentQuery(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer());
    Seg->Closed = true;
    if (Seg->Indices.empty()) Seg->Ready = true;
    Seg.reset();
}

void OpenSegment() {
    if (OpenQueries().empty()) return;
    auto& Seg = ActiveSegment();
    Seg = std::make_shared<QuerySegment>();
    Seg->Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    for (NativeQuery* Q : OpenQueries()) Q->Segments.push_back(Seg);
    if (Internal::IsRenderingActive()) BeginSegmentQuery(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer());
}

} // namespace QueryDetail

QuerySegment::~QuerySegment() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || QueryDetail::QueryPools().empty()) return;
    const uint64_t Completed = ::SplatPortEngine::Renderer::Vulkan::GetCompletedSerial();
    const bool Done = (Serial != 0u && Serial <= Completed);
    const uint64_t SafeSerial = Serial ? Serial : ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    for (uint32_t Q : Indices) {
        if (Done)
            QueryDetail::ReleaseQuery(Q);
        else
            QueryDetail::DeferredFreeQueries().push_back({Q, SafeSerial});
    }
}

namespace Internal {

bool FetchQuerySamples(NativeQuery& Q, bool Wait, uint64_t& OutTotal) {
    if (!Q.Ended) return false;
    OutTotal = 0;
    for (auto& Seg : Q.Segments) {
        if (!Seg->Ready) {
            if (Seg->Serial >= ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial())
                ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
            if (Seg->Serial > ::SplatPortEngine::Renderer::Vulkan::GetCompletedSerial()) {
                if (!Wait || !::SplatPortEngine::Renderer::Vulkan::WaitSerial(Seg->Serial)) return false;
            }
            uint64_t Sum = 0;
            for (uint32_t Index : Seg->Indices) {
                uint64_t Count = 0;
                const VkResult Res =
                    vkGetQueryPoolResults(::SplatPortEngine::Renderer::Vulkan::GetDevice(), QueryDetail::GetPool(Index),
                                          Index % QueryDetail::QueriesPerPool, 1, 8, &Count, 8,
                                          VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
                if (Res != VK_SUCCESS) return false;
                Sum += Count;
            }
            Seg->Samples = Sum;
            Seg->Ready = true;
        }
        OutTotal += Seg->Samples;
    }
    if (!Q.Published) {
        std::array<uint8_t, 64> Counters{};
        for (unsigned Rb = 0; Rb < 4u; ++Rb) {
            const uint64_t Start = 1ull << 63;
            const uint64_t End = (1ull << 63) | (Rb ? 0ull : OutTotal);
            for (unsigned Byte = 0; Byte < 8u; ++Byte) {
                Counters[Rb * 16u + Byte] = uint8_t(Start >> (Byte * 8u));
                Counters[Rb * 16u + 8u + Byte] = uint8_t(End >> (Byte * 8u));
            }
        }
        WriteGuestMemory(Q.Mem, Q.Address, Counters.data(), uint32_t(Counters.size()));
        Q.Published = true;
        const auto& Host = GetHostCallbacks();
        if (Host.QueryRenderPublished) Host.QueryRenderPublished(Q.Address, OutTotal, Host.User);
    }
    return true;
}

NativeQuery* FindQueryByAddr(uint8_t* Mem, uint32_t Address) {
    const auto& Queries = QueryDetail::NativeQueries();
    const auto It = Queries.find({reinterpret_cast<uintptr_t>(Mem), Address});
    return It == Queries.end() ? nullptr : &const_cast<NativeQuery&>(It->second);
}

bool HasOpenQueries() {
    return !QueryDetail::OpenQueries().empty();
}
bool HasActiveQuerySegment() {
    return QueryDetail::ActiveSegment() != nullptr;
}
bool HasEndedUnsubmittedQueries() {
    const uint64_t Rec = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    for (const auto& [Key, Q] : QueryDetail::NativeQueries()) {
        if (!Q.Ended || Q.Published) continue;
        for (const auto& Seg : Q.Segments) {
            if (!Seg->Ready && Seg->Serial >= Rec) return true;
        }
    }
    return false;
}
void QueryRenderingBegin(VkCommandBuffer Cb) {
    QueryDetail::BeginSegmentQuery(Cb);
}
void QueryRenderingEnd(VkCommandBuffer Cb) {
    QueryDetail::EndSegmentQuery(Cb);
}

void ShutdownQueries() {
    QueryDetail::ActiveSegment().reset();
    QueryDetail::OpenQueries().clear();
    QueryDetail::NativeQueries().clear();
    for (VkQueryPool Pool : QueryDetail::QueryPools()) {
        if (Pool) vkDestroyQueryPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(), Pool, nullptr);
    }
    QueryDetail::QueryPools().clear();
    QueryDetail::FreeQueries().clear();
    QueryDetail::DeferredFreeQueries().clear();
    QueryDetail::NextQuery() = 0;
    QueryDetail::QueryActive() = false;
}

} // namespace Internal

} // namespace SplatPortEngine::Renderer::Backends::Gx2
