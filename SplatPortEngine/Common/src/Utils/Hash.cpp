#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Utils/CryptoHash.hpp"

#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <fstream>
#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__GNUC__) || defined(__clang__))
#define SPLAT_CAN_AVX2_HASH 1
#include <immintrin.h>
#else
#define SPLAT_CAN_AVX2_HASH 0
#endif

namespace SplatPortEngine::Utils::Detail {

constexpr std::array<uint32_t, 64> Sha256K = {
    0x428A2F98u, 0x71374491u, 0xB5C0FBCFu, 0xE9B5DBA5u, 0x3956C25Bu, 0x59F111F1u, 0x923F82A4u, 0xAB1C5ED5u,
    0xD807AA98u, 0x12835B01u, 0x243185BEu, 0x550C7DC3u, 0x72BE5D74u, 0x80DEB1FEu, 0x9BDC06A7u, 0xC19BF174u,
    0xE49B69C1u, 0xEFBE4786u, 0x0FC19DC6u, 0x240CA1CCu, 0x2DE92C6Fu, 0x4A7484AAu, 0x5CB0A9DCu, 0x76F988DAu,
    0x983E5152u, 0xA831C66Du, 0xB00327C8u, 0xBF597FC7u, 0xC6E00BF3u, 0xD5A79147u, 0x06CA6351u, 0x14292967u,
    0x27B70A85u, 0x2E1B2138u, 0x4D2C6DFCu, 0x53380D13u, 0x650A7354u, 0x766A0ABBu, 0x81C2C92Eu, 0x92722C85u,
    0xA2BFE8A1u, 0xA81A664Bu, 0xC24B8B70u, 0xC76C51A3u, 0xD192E819u, 0xD6990624u, 0xF40E3585u, 0x106AA070u,
    0x19A4C116u, 0x1E376C08u, 0x2748774Cu, 0x34B0BCB5u, 0x391C0CB3u, 0x4ED8AA4Au, 0x5B9CCA4Fu, 0x682E6FF3u,
    0x748F82EEu, 0x78A5636Fu, 0x84C87814u, 0x8CC70208u, 0x90BEFFFAu, 0xA4506CEBu, 0xBEF9A3F7u, 0xC67178F2u};

struct Sha256Context {
    std::array<uint32_t, 8> State = {0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
                                     0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u};
    std::array<uint8_t, 64> Block{};
    size_t Buffered = 0;
    uint64_t TotalBits = 0;

    void Transform(const uint8_t* Chunk) {
        std::array<uint32_t, 64> W{};
        for (size_t Index = 0; Index < 16; ++Index) {
            W[Index] = ReadBe32(Chunk + Index * 4);
        }
        for (size_t Index = 16; Index < 64; ++Index) {
            const uint32_t S0 = std::rotr(W[Index - 15], 7) ^ std::rotr(W[Index - 15], 18) ^ (W[Index - 15] >> 3);
            const uint32_t S1 = std::rotr(W[Index - 2], 17) ^ std::rotr(W[Index - 2], 19) ^ (W[Index - 2] >> 10);
            W[Index] = W[Index - 16] + S0 + W[Index - 7] + S1;
        }
        auto [A, B, C, D, E, F, G, H] = State;
        for (size_t Index = 0; Index < 64; ++Index) {
            const uint32_t S1 = std::rotr(E, 6) ^ std::rotr(E, 11) ^ std::rotr(E, 25);
            const uint32_t Ch = (E & F) ^ ((~E) & G);
            const uint32_t Temp1 = H + S1 + Ch + Sha256K[Index] + W[Index];
            const uint32_t S0 = std::rotr(A, 2) ^ std::rotr(A, 13) ^ std::rotr(A, 22);
            const uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
            const uint32_t Temp2 = S0 + Maj;
            H = G;
            G = F;
            F = E;
            E = D + Temp1;
            D = C;
            C = B;
            B = A;
            A = Temp1 + Temp2;
        }
        State[0] += A;
        State[1] += B;
        State[2] += C;
        State[3] += D;
        State[4] += E;
        State[5] += F;
        State[6] += G;
        State[7] += H;
    }

    void Update(const uint8_t* Data, size_t Size) {
        TotalBits += uint64_t(Size) * 8ull;
        size_t Pos = 0;
        if (Buffered > 0) {
            while (Pos < Size && Buffered < 64) Block[Buffered++] = Data[Pos++];
            if (Buffered == 64) {
                Transform(Block.data());
                Buffered = 0;
            }
        }
        while (Pos + 64 <= Size) {
            Transform(Data + Pos);
            Pos += 64;
        }
        while (Pos < Size) Block[Buffered++] = Data[Pos++];
    }

    std::string FinalHex() {
        Block[Buffered++] = 0x80u;
        if (Buffered > 56) {
            while (Buffered < 64) Block[Buffered++] = 0;
            Transform(Block.data());
            Buffered = 0;
        }
        while (Buffered < 56) Block[Buffered++] = 0;
        for (int Shift = 56; Shift >= 0; Shift -= 8) Block[Buffered++] = uint8_t(TotalBits >> Shift);
        Transform(Block.data());

        std::string Output;
        Output.reserve(64);
        for (uint32_t Word : State) {
            char Hex[9];
            std::snprintf(Hex, sizeof(Hex), "%08x", Word);
            Output.append(Hex, 8);
        }
        return Output;
    }
};

} // namespace SplatPortEngine::Utils::Detail

namespace SplatPortEngine::Utils {

uint64_t Fnv1a64(std::string_view Data) {
    return Fnv1a64Bytes(reinterpret_cast<const uint8_t*>(Data.data()), Data.size());
}

uint64_t Fnv1a64Bytes(const uint8_t* Data, size_t Size) {
    return Fnv1a64Inline(Data, Size);
}

static inline uint64_t HashBytesTail(const uint8_t* Ptr, size_t Bytes, size_t Pos, uint64_t L0, uint64_t L1,
                                     uint64_t L2, uint64_t L3) {
    for (; Pos + 32 <= Bytes; Pos += 32) {
        uint64_t A = 0, B = 0, C = 0, D = 0;
        std::memcpy(&A, Ptr + Pos, 8);
        std::memcpy(&B, Ptr + Pos + 8, 8);
        std::memcpy(&C, Ptr + Pos + 16, 8);
        std::memcpy(&D, Ptr + Pos + 24, 8);
        L0 = (L0 ^ A) * Fnv1a64Prime;
        L1 = (L1 ^ B) * Fnv1a64Prime;
        L2 = (L2 ^ C) * Fnv1a64Prime;
        L3 = (L3 ^ D) * Fnv1a64Prime;
    }
    for (; Pos + 8 <= Bytes; Pos += 8) {
        uint64_t W = 0;
        std::memcpy(&W, Ptr + Pos, 8);
        L0 = (L0 ^ W) * Fnv1a64Prime;
    }
    for (; Pos < Bytes; ++Pos) L1 = (L1 ^ Ptr[Pos]) * Fnv1a64Prime;
    const uint64_t H = L0 ^ (L1 * GoldenRatio64) ^ (L2 * 0xBF58476D1CE4E5B9ull) ^ (L3 * 0x94D049BB133111EBull);
    return Avalanche64(H ^ Bytes);
}

#if SPLAT_CAN_AVX2_HASH
#if defined(__AVX2__)
static inline uint64_t HashBytesAvx2(const uint8_t* Ptr, size_t Bytes) {
#else
__attribute__((target("avx2"))) static uint64_t HashBytesAvx2(const uint8_t* Ptr, size_t Bytes) {
#endif
    const __m256i K0 = _mm256_set1_epi64x(0x9E3779B1u);
    const __m256i K1 = _mm256_set1_epi64x(0x85EBCA77u);
    __m256i V0 = _mm256_set_epi64x(XxHash64InitLane3, 0, XxHash64Prime2, XxHash64InitLane0);
    __m256i V1 = _mm256_set_epi64x(XxHash64InitLane0 ^ 0x94D049BB133111EBull, XxHash64Prime2 ^ 0xBF58476D1CE4E5B9ull,
                                   GoldenRatio64, XxHash64InitLane3 ^ Fnv1a64Prime);
    size_t Pos = 0;
    for (; Pos + 64 <= Bytes; Pos += 64) {
        const __m256i X0 = _mm256_xor_si256(V0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Ptr + Pos)));
        const __m256i X1 = _mm256_xor_si256(V1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Ptr + Pos + 32)));
        V0 = _mm256_add_epi64(_mm256_mul_epu32(X0, K0), _mm256_mul_epu32(_mm256_srli_epi64(X0, 32), K1));
        V1 = _mm256_add_epi64(_mm256_mul_epu32(X1, K1), _mm256_mul_epu32(_mm256_srli_epi64(X1, 32), K0));
    }
    const __m256i Combined = _mm256_xor_si256(V0, _mm256_xor_si256(_mm256_slli_epi64(V1, 1), _mm256_srli_epi64(V1, 7)));
    alignas(32) uint64_t Lanes[4]{};
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(Lanes), Combined);
    return HashBytesTail(Ptr, Bytes, Pos, Lanes[0], Lanes[1], Lanes[2], Lanes[3]);
}

#if !defined(__AVX2__)
static const bool HasAvx2Support = __builtin_cpu_supports("avx2");
#endif
#endif

uint64_t HashBytes(const void* Data, size_t Bytes) {
    const auto* Ptr = static_cast<const uint8_t*>(Data);
#if SPLAT_CAN_AVX2_HASH
#if defined(__AVX2__)
    if (Bytes >= 64) return HashBytesAvx2(Ptr, Bytes);
#else
    if (HasAvx2Support && Bytes >= 64) return HashBytesAvx2(Ptr, Bytes);
#endif
#endif
    return HashBytesTail(Ptr, Bytes, 0, XxHash64InitLane0, XxHash64Prime2, 0, XxHash64InitLane3);
}

std::string Sha256Hex(const uint8_t* Data, size_t Size) {
    Detail::Sha256Context Ctx;
    if (Data && Size > 0) Ctx.Update(Data, Size);
    return Ctx.FinalHex();
}

std::string FileSha256Hex(const std::string& Path, std::string* OutError) {
    std::ifstream File(Path, std::ios::binary);
    if (!File) {
        if (OutError) *OutError = "Cannot open file for SHA-256: " + Path;
        return {};
    }
    Detail::Sha256Context Ctx;
    std::array<char, 65536> Buffer{};
    while (File) {
        File.read(Buffer.data(), static_cast<std::streamsize>(Buffer.size()));
        const auto Count = static_cast<size_t>(File.gcount());
        if (Count > 0) Ctx.Update(reinterpret_cast<const uint8_t*>(Buffer.data()), Count);
    }
    if (File.bad()) {
        if (OutError) *OutError = "Read error while hashing: " + Path;
        return {};
    }
    return Ctx.FinalHex();
}

Sha256Hasher::Sha256Hasher() : State_(std::make_unique<Detail::Sha256Context>()) {}

Sha256Hasher::~Sha256Hasher() = default;

void Sha256Hasher::Update(const void* Data, size_t Size) {
    if (State_ && Data && Size > 0) State_->Update(static_cast<const uint8_t*>(Data), Size);
}

std::string Sha256Hasher::HexDigest() {
    if (!State_) return {};
    Detail::Sha256Context Copy = *State_;
    return Copy.FinalHex();
}

std::string Sha256Hex(std::string_view Data) {
    return Sha256Hex(reinterpret_cast<const uint8_t*>(Data.data()), Data.size());
}

} // namespace SplatPortEngine::Utils
