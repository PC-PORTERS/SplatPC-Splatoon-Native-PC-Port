#include "CollectorDetail.hpp"

#include <cstring>

namespace SplatPortEngine::Tools::CachePrepare {

std::vector<uint8_t> SerializeTranslationBlob(uint64_t Key, const std::string& Vs, const std::string& Ps,
                                              const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info) {
    std::vector<uint8_t> Out;
    auto Write = [&](const void* Ptr, size_t Bytes) {
        const auto* B = static_cast<const uint8_t*>(Ptr);
        Out.insert(Out.end(), B, B + Bytes);
    };
    auto WriteU32 = [&](uint32_t V) { Write(&V, 4u); };
    auto WriteStr = [&](const std::string& S) {
        const uint32_t N = static_cast<uint32_t>(S.size());
        WriteU32(N);
        Write(S.data(), N);
    };

    WriteU32(TranslationMagic);
    WriteU32(TranslationVersion);
    Write(&Key, 8u);
    WriteStr(Vs);
    WriteStr(Ps);
    for (const auto& I : Info) {
        WriteU32(static_cast<uint32_t>(I.Remapped.size()));
        Write(I.Remapped.data(), I.Remapped.size() * sizeof(Renderer::Gx2::R700UniformEntry));
        Write(I.AttributeLocations.data(), sizeof(I.AttributeLocations));
        Write(I.BufferBindings.data(), sizeof(I.BufferBindings));
        WriteU32(I.UniformMode);
        WriteU32(I.RegisterCount);
        Write(I.TextureCompare.data(), sizeof(I.TextureCompare));
        WriteU32(I.StreamoutMask);
        Write(I.StreamoutStrides.data(), sizeof(I.StreamoutStrides));
        for (const auto& Words : I.StreamoutWrittenWords) {
            WriteU32(static_cast<uint32_t>(Words.size()));
            Write(Words.data(), Words.size());
        }
        Write(&I.Vk, sizeof(I.Vk));
    }
    WriteU32(TranslationMagic);
    return Out;
}

bool ParseTranslationBlob(std::span<const uint8_t> Bytes, uint64_t ExpectedKey, bool Preloaded, std::string& OutVs,
                          std::string& OutPs, std::array<Renderer::Gx2::R700TranslationInfo, 2>& OutInfo) {
    size_t Pos = 0u;
    bool Ok = true;
    auto Read = [&](void* Ptr, size_t BytesCount) {
        if (!Ok || BytesCount == 0u) return;
        if (Pos + BytesCount > Bytes.size()) {
            Ok = false;
            return;
        }
        std::memcpy(Ptr, Bytes.data() + Pos, BytesCount);
        Pos += BytesCount;
    };
    auto ReadU32 = [&] {
        uint32_t V = 0u;
        Read(&V, 4u);
        return V;
    };
    auto ReadStr = [&](std::string& Dst) {
        const uint32_t N = ReadU32();
        if (!Ok || N > (64u << 20)) {
            Ok = false;
            return;
        }
        Dst.resize(N);
        Read(Dst.data(), N);
    };

    uint64_t StoredKey = 0u;
    if (ReadU32() != TranslationMagic || ReadU32() != TranslationVersion) Ok = false;
    Read(&StoredKey, 8u);
    if (StoredKey != (Preloaded ? 0ull : ExpectedKey)) Ok = false;
    if (Ok) ReadStr(OutVs);
    if (Ok) ReadStr(OutPs);
    for (auto& I : OutInfo) {
        if (!Ok) break;
        const uint32_t Remapped = ReadU32();
        if (Remapped > 65536u) {
            Ok = false;
            break;
        }
        I.Remapped.resize(Remapped);
        Read(I.Remapped.data(), Remapped * sizeof(Renderer::Gx2::R700UniformEntry));
        Read(I.AttributeLocations.data(), sizeof(I.AttributeLocations));
        Read(I.BufferBindings.data(), sizeof(I.BufferBindings));
        I.UniformMode = ReadU32();
        I.RegisterCount = ReadU32();
        Read(I.TextureCompare.data(), sizeof(I.TextureCompare));
        I.StreamoutMask = ReadU32();
        Read(I.StreamoutStrides.data(), sizeof(I.StreamoutStrides));
        for (auto& Words : I.StreamoutWrittenWords) {
            const uint32_t N = ReadU32();
            if (N > (1u << 20)) {
                Ok = false;
                break;
            }
            Words.resize(N);
            Read(Words.data(), N);
        }
        Read(&I.Vk, sizeof(I.Vk));
    }
    if (ReadU32() != TranslationMagic) Ok = false;
    return Ok;
}

} // namespace SplatPortEngine::Tools::CachePrepare
