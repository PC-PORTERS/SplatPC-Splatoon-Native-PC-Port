#include "Online/Backends/SplatPcServer/Boss/PyRandom.hpp"
#include "Utils/CryptoHash.hpp"

#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

PyRandom::PyRandom(std::string_view Seed) {
    std::string Bytes(Seed);
    const auto Digest = Utils::Sha512Bytes(Seed);
    Bytes.append(reinterpret_cast<const char*>(Digest.data()), Digest.size());
    size_t First = 0;
    while (First < Bytes.size() && Bytes[First] == 0) ++First;
    std::vector<uint32_t> Key;
    for (size_t End = Bytes.size(); End > First;) {
        const size_t Begin = End >= First + 4 ? End - 4 : First;
        uint32_t Word = 0;
        for (size_t I = Begin; I < End; ++I) Word = (Word << 8) | static_cast<uint8_t>(Bytes[I]);
        Key.push_back(Word);
        End = Begin;
    }
    if (Key.empty()) Key.push_back(0);
    InitByArray(Key);
}

void PyRandom::InitByArray(const std::vector<uint32_t>& Key) {
    State_[0] = 19650218u;
    for (int I = 1; I < 624; ++I) State_[I] = 1812433253u * (State_[I - 1] ^ (State_[I - 1] >> 30)) + uint32_t(I);
    size_t I = 1, J = 0;
    for (size_t K = Key.size() > 624 ? Key.size() : 624; K; --K) {
        State_[I] = (State_[I] ^ ((State_[I - 1] ^ (State_[I - 1] >> 30)) * 1664525u)) + Key[J] + uint32_t(J);
        if (++I >= 624) {
            State_[0] = State_[623];
            I = 1;
        }
        if (++J >= Key.size()) J = 0;
    }
    for (size_t K = 623; K; --K) {
        State_[I] = (State_[I] ^ ((State_[I - 1] ^ (State_[I - 1] >> 30)) * 1566083941u)) - uint32_t(I);
        if (++I >= 624) {
            State_[0] = State_[623];
            I = 1;
        }
    }
    State_[0] = 0x80000000u;
    Index_ = 624;
}

uint32_t PyRandom::Next32() {
    if (Index_ >= 624) {
        for (int K = 0; K < 624; ++K) {
            const uint32_t Y = (State_[K] & 0x80000000u) | (State_[(K + 1) % 624] & 0x7FFFFFFFu);
            State_[K] = State_[(K + 397) % 624] ^ (Y >> 1) ^ ((Y & 1u) ? 0x9908B0DFu : 0u);
        }
        Index_ = 0;
    }
    uint32_t Y = State_[Index_++];
    Y ^= Y >> 11;
    Y ^= (Y << 7) & 0x9D2C5680u;
    Y ^= (Y << 15) & 0xEFC60000u;
    Y ^= Y >> 18;
    return Y;
}

uint32_t PyRandom::GetRandBits(int Bits) {
    return Next32() >> (32 - Bits);
}

uint32_t PyRandom::RandBelow(uint32_t N) {
    if (N == 0) return 0;
    int Bits = 0;
    for (uint32_t V = N; V; V >>= 1) ++Bits;
    uint32_t R = GetRandBits(Bits);
    while (R >= N) R = GetRandBits(Bits);
    return R;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss
