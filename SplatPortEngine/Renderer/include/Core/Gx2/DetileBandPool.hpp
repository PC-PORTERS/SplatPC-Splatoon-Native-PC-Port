#pragma once

#include <functional>

namespace SplatPortEngine::Renderer::Gx2::Detail {

// Worker pool that splits large mip0 detile transfers into independent row bands.
class DetileBandPool {
public:
    static DetileBandPool& Instance();
    unsigned Workers() const;
    void Run(unsigned Bands, const std::function<void(unsigned)>& Fn);
};

} // namespace SplatPortEngine::Renderer::Gx2::Detail
