#include "Types.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace SplatPortEngine::Tools::CachePrepare {

bool DecompressYaz0(std::span<const uint8_t> Src, std::vector<uint8_t>& Dst) {
    if (Src.size() < 16u || std::memcmp(Src.data(), "Yaz0", 4u) != 0) return false;
    const uint32_t UncompSize = ReadU32Be(Src.data() + 4u);
    if (UncompSize > (512u << 20)) return false;
    Dst.resize(UncompSize);
    size_t Sp = 16u;
    size_t Dp = 0u;
    uint32_t ValidBits = 0u;
    uint8_t Code = 0u;
    while (Dp < UncompSize && Sp < Src.size()) {
        if (ValidBits == 0u) {
            Code = Src[Sp++];
            ValidBits = 8u;
        }
        if ((Code & 0x80u) != 0u) {
            Dst[Dp++] = Src[Sp++];
        } else {
            if (Sp + 2u > Src.size()) break;
            const uint8_t B1 = Src[Sp++];
            const uint8_t B2 = Src[Sp++];
            const size_t Dist = (size_t(B1 & 0x0Fu) << 8) | B2;
            if (Dist + 1u > Dp) return false;
            size_t CopyPos = Dp - (Dist + 1u);
            size_t N = B1 >> 4;
            if (N == 0u) {
                if (Sp >= Src.size()) break;
                N = size_t(Src[Sp++]) + 0x12u;
            } else {
                N += 2u;
            }
            for (size_t I = 0u; I < N && Dp < UncompSize; ++I) Dst[Dp++] = Dst[CopyPos++];
        }
        Code <<= 1;
        --ValidBits;
    }
    return Dp == UncompSize;
}

bool ParseSarc(std::span<const uint8_t> Buf, std::vector<SarcEntry>& OutEntries) {
    OutEntries.clear();
    if (Buf.size() < 20u || std::memcmp(Buf.data(), "SARC", 4u) != 0) return false;
    const bool Be = (Buf[6] == 0xFEu && Buf[7] == 0xFFu);
    auto U16 = [&](size_t Off) { return Be ? ReadU16Be(Buf.data() + Off) : ReadU16Le(Buf.data() + Off); };
    auto U32 = [&](size_t Off) { return Be ? ReadU32Be(Buf.data() + Off) : ReadU32Le(Buf.data() + Off); };

    const uint32_t DataOff = U32(12u);
    const size_t SfatOff = 0x14u;
    if (SfatOff + 12u > Buf.size() || std::memcmp(Buf.data() + SfatOff, "SFAT", 4u) != 0) return false;
    const uint16_t NodeCount = U16(SfatOff + 6u);
    const size_t NodesOff = SfatOff + 12u;
    const size_t SfntOff = NodesOff + size_t(NodeCount) * 16u;
    if (SfntOff + 8u > Buf.size() || std::memcmp(Buf.data() + SfntOff, "SFNT", 4u) != 0) return false;
    if (DataOff < SfntOff + 8u || DataOff > Buf.size()) return false;

    OutEntries.reserve(NodeCount);
    for (uint16_t I = 0u; I < NodeCount; ++I) {
        const size_t N = NodesOff + size_t(I) * 16u;
        const uint32_t Flags = U32(N + 4u);
        const uint32_t Start = U32(N + 8u);
        const uint32_t End = U32(N + 12u);
        if (End < Start || size_t(DataOff) + End > Buf.size()) continue;
        std::string Name = ((Flags & 0x01000000u) != 0u) ? ReadCstr(Buf, SfntOff + 8u + size_t(Flags & 0xFFFFu) * 4u)
                                                         : ("node_" + std::to_string(I));
        OutEntries.push_back({std::move(Name), Buf.subspan(size_t(DataOff) + Start, End - Start)});
    }
    return true;
}

uint64_t BytesHash(const void* Data, size_t Bytes) {
    KeyHash H;
    H.Add(Data, Bytes);
    return H.Finish();
}

uint64_t TranslationBodyHash(const std::vector<uint8_t>& Blob) {
    KeyHash H;
    H.Add(Blob.data(), std::min<size_t>(Blob.size(), 8u));
    if (Blob.size() > 16u) H.Add(Blob.data() + 16u, Blob.size() - 16u);
    return H.Finish();
}

} // namespace SplatPortEngine::Tools::CachePrepare
