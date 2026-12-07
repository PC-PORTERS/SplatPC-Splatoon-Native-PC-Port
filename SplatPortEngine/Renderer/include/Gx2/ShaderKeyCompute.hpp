#pragma once

#include "Gx2/R700Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"
#include "Utils/Binary.hpp"

#include <cstdint>
#include <cstring>
#include <span>

namespace SplatPortEngine::Renderer::Gx2 {

inline constexpr uint32_t ExactKeyTag = 0x45584B33u; // "EXK3"

struct ShaderProgramKeys {
    uint64_t ExactKey{0};
    uint64_t ExactBase{0};
    uint64_t CanonKey{0};
    R700TranslationReads VsReads{};
    R700TranslationReads PsReads{};
};

struct KeyHash {
    uint64_t Lane[4]{Utils::XxHash64InitLane0, Utils::XxHash64Prime2, 0x0ull, Utils::XxHash64InitLane3};

    static uint64_t Rotl(uint64_t V, int R) { return (V << R) | (V >> (64 - R)); }

    static uint64_t Round(uint64_t Acc, uint64_t Input) {
        Acc += Input * Utils::XxHash64Prime2;
        Acc = Rotl(Acc, 31);
        return Acc * Utils::XxHash64Prime1;
    }

    void Add(const void* Data, size_t Bytes) {
        const auto* Ptr = static_cast<const uint8_t*>(Data);
        Lane[0] = Round(Lane[0], Bytes);
        size_t I = 0u;
        for (; I + 32u <= Bytes; I += 32u) {
            uint64_t W[4]{};
            std::memcpy(W, Ptr + I, 32u);
            Lane[0] = Round(Lane[0], W[0]);
            Lane[1] = Round(Lane[1], W[1]);
            Lane[2] = Round(Lane[2], W[2]);
            Lane[3] = Round(Lane[3], W[3]);
        }
        unsigned L = 1u;
        for (; I + 8u <= Bytes; I += 8u, L = (L + 1u) & 3u) {
            uint64_t W = 0u;
            std::memcpy(&W, Ptr + I, 8u);
            Lane[L] = Round(Lane[L], W);
        }
        if (I < Bytes) {
            uint64_t W = 0u;
            std::memcpy(&W, Ptr + I, Bytes - I);
            Lane[L] = Round(Lane[L], W);
        }
    }

    uint64_t Finish() const {
        uint64_t H = Rotl(Lane[0], 1) + Rotl(Lane[1], 7) + Rotl(Lane[2], 12) + Rotl(Lane[3], 18);
        // Standard xxHash64 final avalanche.
        H ^= H >> 33;
        H *= Utils::XxHash64Prime2;
        H ^= H >> 29;
        H *= Utils::XxHash64Prime3;
        H ^= H >> 32;
        return H;
    }
};

ShaderProgramKeys ComputeShaderKeys(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                                    std::span<const uint32_t> Regs, std::span<const R700FetchAttribute> Attributes,
                                    uint32_t NumAttribs, uint32_t Rect, uint32_t Points);

} // namespace SplatPortEngine::Renderer::Gx2
