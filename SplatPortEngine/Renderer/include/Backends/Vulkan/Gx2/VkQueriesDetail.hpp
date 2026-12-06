#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::QueryDetail {

inline constexpr uint32_t QueriesPerPool = 256u;

struct DeferredFreeQuery {
    uint32_t Query{0};
    uint64_t Serial{0};
};

std::vector<VkQueryPool>& QueryPools();
std::vector<uint32_t>& FreeQueries();
std::vector<DeferredFreeQuery>& DeferredFreeQueries();
uint32_t& NextQuery();
bool& QueryActive();
uint32_t& ActiveQuery();

std::map<std::pair<uintptr_t, uint32_t>, NativeQuery>& NativeQueries();
std::set<NativeQuery*>& OpenQueries();
std::shared_ptr<QuerySegment>& ActiveSegment();
unsigned& PendingSubmitCount();
uint64_t& PendingSubmitSerial();

VkQueryPool GetPool(uint32_t Q);
void ReleaseQuery(uint32_t Q);
void BeginSegmentQuery(VkCommandBuffer Cb);
void EndSegmentQuery(VkCommandBuffer Cb);
void CloseSegment();
void OpenSegment();

} // namespace SplatPortEngine::Renderer::Backends::Gx2::QueryDetail

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool FetchQuerySamples(NativeQuery& Q, bool Wait, uint64_t& OutTotal);
NativeQuery* FindQueryByAddr(uint8_t* Mem, uint32_t Address);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
