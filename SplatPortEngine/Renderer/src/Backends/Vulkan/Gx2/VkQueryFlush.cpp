#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2 {

namespace Internal {
bool FetchQuerySamples(NativeQuery& Q, bool Wait, uint64_t& OutTotal);
NativeQuery* FindQueryByAddr(uint8_t* Mem, uint32_t Address);
} // namespace Internal

bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    if (!Output || !Internal::MemoryAccessible(Mem, Output, 8u)) return false;
    const uint64_t Zero = 0;
    Internal::WriteGuestMemory(Mem, Output, &Zero, 8u);
    NativeQuery* Q = Internal::FindQueryByAddr(Mem, Address);
    uint64_t Samples = 0;
    if (Q) QueryPoll();
    if (Q && !Internal::FetchQuerySamples(*Q, false, Samples)) return false;
    if (!Address || !Internal::MemoryAccessible(Mem, Address, 64u)) return false;
    Samples = 0;
    for (unsigned Rb = 0; Rb < 4u; ++Rb) {
        const uint64_t Start = Internal::ReadGuestU64(Mem, Address + Rb * 16u);
        const uint64_t End = Internal::ReadGuestU64(Mem, Address + Rb * 16u + 8u);
        if (!(Start & (1ull << 63)) || !(End & (1ull << 63))) return false;
        Samples += End - Start;
    }
    uint8_t Be[8]{};
    for (unsigned I = 0; I < 8u; ++I) Be[I] = uint8_t(Samples >> (56u - I * 8u));
    Internal::WriteGuestMemory(Mem, Output, Be, 8u);
    return true;
}

void ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    NativeQuery* Q = Internal::FindQueryByAddr(Mem, Address);
    uint64_t Samples = 0;
    if ((Type != 0u && Type != 2u) || !Q || Q->Type != Type) {
        Internal::State().ConditionalDraw = true;
        return;
    }
    const bool Ready = Internal::FetchQuerySamples(*Q, false, Samples);
    (void)NoWait;
    Internal::State().ConditionalDraw = !Ready || ((Samples != 0u) == PixelsPass);
}

void ConditionalEnd() {
    Internal::State().ConditionalDraw = true;
}

void FlushRenderer() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    if (Internal::HasEndedUnsubmittedQueries()) {
        Internal::EndRendering();
        Internal::FlushAllPendingClears();
        ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
    }
    QueryPoll();
    if (Internal::HasPendingStreamouts()) Internal::FlushCompletedStreamouts(nullptr);
}

bool FinishRenderer() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return false;
    Internal::EndRendering();
    Internal::FlushAllPendingClears();
    if (Renderer::Gx2::FrameInterp::IsModeEnabled() && !Internal::HasPendingStreamouts()) {
        ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
        QueryPoll();
        return true;
    }
    const bool Ok = ::SplatPortEngine::Renderer::Vulkan::FinishCommands();
    if (Ok && Internal::HasPendingStreamouts()) Internal::FlushStreamouts(nullptr);
    QueryPoll();
    return Ok;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
