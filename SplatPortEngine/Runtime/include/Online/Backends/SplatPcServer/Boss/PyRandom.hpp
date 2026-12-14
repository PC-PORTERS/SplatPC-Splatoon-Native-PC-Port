#pragma once

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

class PyRandom {
public:
    explicit PyRandom(std::string_view Seed);
    uint32_t Next32();
    uint32_t GetRandBits(int Bits);
    uint32_t RandBelow(uint32_t N);

    template <typename T> void Shuffle(std::vector<T>& Items) {
        for (size_t I = Items.size(); I-- > 1;) std::swap(Items[I], Items[RandBelow(static_cast<uint32_t>(I + 1))]);
    }

private:
    void InitByArray(const std::vector<uint32_t>& Key);
    uint32_t State_[624]{};
    int Index_{625};
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss
