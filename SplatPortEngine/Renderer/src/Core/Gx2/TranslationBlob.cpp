#include "Gx2/TranslationBlob.hpp"

#include <cstring>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

void WriteBytes(std::vector<uint8_t>& Out, const void* Src, size_t Size) {
    if (Size == 0u) return;
    const auto* Ptr = static_cast<const uint8_t*>(Src);
    Out.insert(Out.end(), Ptr, Ptr + Size);
}

void WriteU32(std::vector<uint8_t>& Out, uint32_t Value) {
    WriteBytes(Out, &Value, sizeof(Value));
}

void WriteStr(std::vector<uint8_t>& Out, const std::string& Str) {
    WriteU32(Out, static_cast<uint32_t>(Str.size()));
    WriteBytes(Out, Str.data(), Str.size());
}

void WriteStageKey(std::vector<uint8_t>& Out, const SpirvStageKey& Key) {
    WriteBytes(Out, &Key.A, sizeof(Key.A));
    WriteBytes(Out, &Key.B, sizeof(Key.B));
    WriteBytes(Out, &Key.Size, sizeof(Key.Size));
    WriteU32(Out, Key.Stage);
}

void WriteInfos(std::vector<uint8_t>& Out, const std::array<R700TranslationInfo, 2>& Info) {
    for (const auto& Stage : Info) {
        WriteU32(Out, static_cast<uint32_t>(Stage.Remapped.size()));
        WriteBytes(Out, Stage.Remapped.data(), Stage.Remapped.size() * sizeof(R700UniformEntry));
        WriteBytes(Out, Stage.AttributeLocations.data(), sizeof(Stage.AttributeLocations));
        WriteBytes(Out, Stage.BufferBindings.data(), sizeof(Stage.BufferBindings));
        WriteU32(Out, Stage.UniformMode);
        WriteU32(Out, Stage.RegisterCount);
        WriteBytes(Out, Stage.TextureCompare.data(), sizeof(Stage.TextureCompare));
        WriteU32(Out, Stage.StreamoutMask);
        WriteBytes(Out, Stage.StreamoutStrides.data(), sizeof(Stage.StreamoutStrides));
        for (const auto& Words : Stage.StreamoutWrittenWords) {
            WriteU32(Out, static_cast<uint32_t>(Words.size()));
            WriteBytes(Out, Words.data(), Words.size());
        }
        WriteBytes(Out, &Stage.Vk, sizeof(Stage.Vk));
    }
}

struct BlobReader {
    std::span<const uint8_t> Bytes;
    size_t Pos{0};
    bool Ok{true};

    void Read(void* Dst, size_t Size) {
        if (!Ok || Size == 0u) return;
        if (Pos + Size > Bytes.size()) {
            Ok = false;
            return;
        }
        std::memcpy(Dst, Bytes.data() + Pos, Size);
        Pos += Size;
    }

    uint32_t ReadU32() {
        uint32_t Value = 0u;
        Read(&Value, sizeof(Value));
        return Value;
    }

    void ReadStr(std::string& Out) {
        const uint32_t Len = ReadU32();
        if (!Ok || Len > (64u << 20)) {
            Ok = false;
            return;
        }
        Out.resize(Len);
        Read(Out.data(), Len);
    }

    void ReadStageKey(SpirvStageKey& Out) {
        Read(&Out.A, sizeof(Out.A));
        Read(&Out.B, sizeof(Out.B));
        Read(&Out.Size, sizeof(Out.Size));
        Out.Stage = ReadU32();
    }
};

} // namespace Detail

using Detail::BlobReader;
using Detail::WriteBytes;
using Detail::WriteInfos;
using Detail::WriteStageKey;
using Detail::WriteStr;
using Detail::WriteU32;

std::vector<uint8_t> SerializeTranslationBlobGlsl(uint64_t Key, const std::string& Vs, const std::string& Ps,
                                                  const std::array<R700TranslationInfo, 2>& Info) {
    std::vector<uint8_t> Out;
    Out.reserve(Vs.size() + Ps.size() + Info.size() * 512u + 64u);
    WriteU32(Out, TranslationMagic);
    WriteU32(Out, TranslationVersionGlsl);
    WriteBytes(Out, &Key, sizeof(Key));
    WriteStr(Out, Vs);
    WriteStr(Out, Ps);
    WriteInfos(Out, Info);
    WriteU32(Out, TranslationMagic);
    return Out;
}

std::vector<uint8_t> SerializeTranslationBlobSpirvOnly(uint64_t Key, const std::array<SpirvStageKey, 3>& SpirvKeys,
                                                       const std::array<R700TranslationInfo, 2>& Info) {
    std::vector<uint8_t> Out;
    Out.reserve(Info.size() * 512u + 128u);
    WriteU32(Out, TranslationMagic);
    WriteU32(Out, TranslationVersionSpirvOnly);
    WriteBytes(Out, &Key, sizeof(Key));
    for (const auto& StageKey : SpirvKeys) WriteStageKey(Out, StageKey);
    WriteInfos(Out, Info);
    WriteU32(Out, TranslationMagic);
    return Out;
}

bool ParseTranslationBlob(std::span<const uint8_t> Bytes, uint64_t ExpectedKey, bool AllowZeroKey,
                          TranslationBlobData& Out) {
    Out = {};
    BlobReader R{Bytes};
    if (R.ReadU32() != TranslationMagic) return false;
    Out.Version = R.ReadU32();
    if (Out.Version != TranslationVersionGlsl && Out.Version != TranslationVersionSpirvOnly) return false;

    R.Read(&Out.Key, sizeof(Out.Key));
    if (!R.Ok) return false;
    if (Out.Key != ExpectedKey && !(AllowZeroKey && Out.Key == 0ull)) return false;

    if (Out.Version == TranslationVersionGlsl) {
        R.ReadStr(Out.VsGlsl);
        R.ReadStr(Out.PsGlsl);
    } else {
        for (auto& StageKey : Out.SpirvKeys) R.ReadStageKey(StageKey);
    }

    for (auto& Stage : Out.Info) {
        if (!R.Ok) break;
        const uint32_t Remapped = R.ReadU32();
        if (Remapped > 65536u) {
            R.Ok = false;
            break;
        }
        Stage.Remapped.resize(Remapped);
        R.Read(Stage.Remapped.data(), Remapped * sizeof(R700UniformEntry));
        R.Read(Stage.AttributeLocations.data(), sizeof(Stage.AttributeLocations));
        R.Read(Stage.BufferBindings.data(), sizeof(Stage.BufferBindings));
        Stage.UniformMode = R.ReadU32();
        Stage.RegisterCount = R.ReadU32();
        R.Read(Stage.TextureCompare.data(), sizeof(Stage.TextureCompare));
        Stage.StreamoutMask = R.ReadU32();
        R.Read(Stage.StreamoutStrides.data(), sizeof(Stage.StreamoutStrides));
        for (auto& Words : Stage.StreamoutWrittenWords) {
            const uint32_t N = R.ReadU32();
            if (N > (1u << 20)) {
                R.Ok = false;
                break;
            }
            Words.resize(N);
            R.Read(Words.data(), N);
        }
        R.Read(&Stage.Vk, sizeof(Stage.Vk));
    }
    return R.Ok && R.ReadU32() == TranslationMagic;
}

} // namespace SplatPortEngine::Renderer::Gx2
