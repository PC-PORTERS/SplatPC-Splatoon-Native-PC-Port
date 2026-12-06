#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Cafe/Gx2/Gx2QueriesDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"

namespace SplatPortEngine::Runtime::Cafe {
namespace Gx2Detail {

std::mutex& QueryGenMutex() {
    static std::mutex M;
    return M;
}
std::unordered_map<uint32_t, QueryGeneration>& QueryGenerations() {
    static std::unordered_map<uint32_t, QueryGeneration> Map;
    return Map;
}
std::mutex& QuerySeqMutex() {
    static std::mutex M;
    return M;
}
std::condition_variable& QuerySeqCv() {
    static std::condition_variable Cv;
    return Cv;
}
uint64_t& QuerySeqValue() {
    static uint64_t Seq = 0;
    return Seq;
}

void BumpQuerySeq() {
    {
        std::lock_guard Guard(QuerySeqMutex());
        ++QuerySeqValue();
    }
    QuerySeqCv().notify_all();
}

bool ReadPublishedQuery(uint32_t Address, uint8_t* Mem, uint64_t& Samples) {
    std::lock_guard Guard(QueryGenMutex());
    const auto It = QueryGenerations().find(Address);
    if (It == QueryGenerations().end()) return false;
    auto& G = It->second;
    if (G.Listed && !Renderer::Gx2::IsAsyncQueueIdle()) {
        if (G.Issued > G.Executed) return false;
    }
    if (!G.Executed || G.Published != G.Executed || G.Issued > G.Executed) return false;
    G.PendingReads = 0u;
    Samples = 0u;
    for (unsigned Rb = 0; Rb < 4u; ++Rb) {
        const uint64_t Start = Bswap64(Read64(Mem, Address + Rb * 16u));
        const uint64_t End = Bswap64(Read64(Mem, Address + Rb * 16u + 8u));
        if (!(Start & (1ull << 63)) || !(End & (1ull << 63))) return false;
        Samples += End - Start;
    }
    if (Samples) G.LastVisible = Samples;
    return true;
}

void QueryListIssued(uint32_t Address) {
    std::lock_guard Guard(QueryGenMutex());
    ++QueryGenerations()[Address].Issued;
}

} // namespace Gx2Detail

void Gx2QueryRenderBegin(uint32_t Address) {
    std::lock_guard Guard(Gx2Detail::QueryGenMutex());
    auto& Map = Gx2Detail::QueryGenerations();
    if (Map.size() > 4096u) {
        std::erase_if(Map, [Address](const auto& Item) {
            return Item.first != Address && Item.second.Ended && Item.second.Published == Item.second.Executed &&
                   Item.second.PendingReads == 0u;
        });
    }
    auto& G = Map[Address];
    ++G.Executed;
    G.Ended = false;
    G.Serial = UINT64_MAX;
    Gx2Detail::BumpQuerySeq();
}

void Gx2QueryRenderEnd(uint32_t Address, uint64_t Serial) {
    std::lock_guard Guard(Gx2Detail::QueryGenMutex());
    auto& G = Gx2Detail::QueryGenerations()[Address];
    G.Ended = true;
    G.Serial = Serial;
    Gx2Detail::BumpQuerySeq();
}

void Gx2QueryRenderPublished(uint32_t Address, uint64_t Samples) {
    std::lock_guard Guard(Gx2Detail::QueryGenMutex());
    auto& G = Gx2Detail::QueryGenerations()[Address];
    G.Published = G.Executed;
    G.PublishedSamples = Samples;
    G.HasSamples = true;
    Gx2Detail::BumpQuerySeq();
}

} // namespace SplatPortEngine::Runtime::Cafe
