#include "Gx2/RenderApi.hpp"
#include "Backends/Backend.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

void DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances,
                uint32_t FirstInstance) {
    Backends::Backend::DrawArrays(PrimType, Count, FirstVertex, Mem, Instances, FirstInstance);
}

void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr, uint32_t FirstVertex,
                 uint8_t* Mem, uint32_t Instances, uint32_t FirstInstance) {
    Backends::Backend::DrawIndexed(PrimType, Count, IndexType, IdxGuestAddr, FirstVertex, Mem, Instances,
                                   FirstInstance);
}

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Backend::QueryBegin(Type, Address, Mem);
}

void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Backend::QueryEnd(Type, Address, Mem);
}

bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    return Backends::Backend::QueryGetOcclusionResult(Address, Output, Mem);
}

void QueryPoll() {
    Backends::Backend::QueryPoll();
}

void QueryPollCompleted() {
    Backends::Backend::QueryPollCompleted();
}

void QueryServiceWaiter() {
    Backends::Backend::QueryServiceWaiter();
}

void ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    Backends::Backend::QueryBeginConditionalRender(Type, Address, NoWait, PixelsPass, Mem);
}

void ConditionalEnd() {
    Backends::Backend::QueryEndConditionalRender();
}

void FlushRenderer() {
    Backends::Backend::Flush();
}

bool FinishRenderer() {
    return Backends::Backend::DrawDone();
}

void FlushPendingStreamouts(uint8_t* Mem) {
    Backends::Backend::FlushPendingStreamouts(Mem);
}

} // namespace SplatPortEngine::Renderer::Gx2
