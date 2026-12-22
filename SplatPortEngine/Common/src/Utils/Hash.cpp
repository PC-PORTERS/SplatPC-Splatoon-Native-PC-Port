#include "Utils.hpp"
#include "cstdlib"
#include "random"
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
    const __m256i S0 =
        _mm256_set_epi64x(0x9E3779B185EBCA87ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x85EBCA77C2B2AE63ull);
    const __m256i S1 =
        _mm256_set_epi64x(0x27D4EB2F165667C5ull, 0xBF58476D1CE4E5B9ull, 0x94D049BB133111EBull, 0x60EA27EEADC0B5D6ull);
    __m256i V0 = _mm256_set_epi64x(XxHash64InitLane3, 0, XxHash64Prime2, XxHash64InitLane0);
    __m256i V1 = _mm256_set_epi64x(XxHash64InitLane0 ^ 0x94D049BB133111EBull, XxHash64Prime2 ^ 0xBF58476D1CE4E5B9ull,
                                   GoldenRatio64, XxHash64InitLane3 ^ Fnv1a64Prime);
    auto MixPair = [](__m256i& A, __m256i& B, const uint8_t* Src, const __m256i SA, const __m256i SB) {
        // Compute data mixing independently of accumulators so vpmuludq overlaps across lanes; V*3 is bijective.
        const __m256i DA = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Src));
        const __m256i DB = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Src + 32));
        const __m256i XA = _mm256_xor_si256(DA, SA);
        const __m256i XB = _mm256_xor_si256(DB, SB);
        const __m256i MA = _mm256_mul_epu32(XA, _mm256_srli_epi64(XA, 32));
        const __m256i MB = _mm256_mul_epu32(XB, _mm256_srli_epi64(XB, 32));
        A = _mm256_add_epi64(_mm256_add_epi64(A, _mm256_slli_epi64(A, 1)), _mm256_add_epi64(DB, MA));
        B = _mm256_add_epi64(_mm256_add_epi64(B, _mm256_slli_epi64(B, 1)), _mm256_add_epi64(DA, MB));
    };

    size_t Pos = 0;
    if (Bytes >= 256) {
        const __m256i S2 = _mm256_set_epi64x(0x61C8864E7A143579ull, 0x9E3779B97F4A7C15ull, 0xFF51AFD7ED558CCDull,
                                             0xC4CEB9FE1A85EC53ull);
        const __m256i S3 = _mm256_set_epi64x(0xD6E8FEB86659FD93ull, 0xA0761D6478BD642Full, 0xE7037ED1A0B428DBull,
                                             0x8EBC6AF09C88C6E3ull);
        __m256i V2 = _mm256_xor_si256(V0, S2);
        __m256i V3 = _mm256_xor_si256(V1, S3);
        for (; Pos + 128 <= Bytes; Pos += 128) {
            MixPair(V0, V1, Ptr + Pos, S0, S1);
            MixPair(V2, V3, Ptr + Pos + 64, S2, S3);
        }
        V0 = _mm256_xor_si256(V0, _mm256_xor_si256(_mm256_slli_epi64(V2, 3), _mm256_srli_epi64(V2, 11)));
        V1 = _mm256_xor_si256(V1, _mm256_xor_si256(_mm256_slli_epi64(V3, 5), _mm256_srli_epi64(V3, 7)));
    }
    for (; Pos + 64 <= Bytes; Pos += 64) MixPair(V0, V1, Ptr + Pos, S0, S1);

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

namespace Detail {

const uint32_t Md5K[64] = {
    0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
    0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
    0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
    0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
    0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
    0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
    0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
    0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u,
};

const uint32_t Md5S[64] = {
    7u,  12u, 17u, 22u, 7u,  12u, 17u, 22u, 7u,  12u, 17u, 22u, 7u,  12u, 17u, 22u, 5u,  9u,  14u, 20u, 5u,  9u,
    14u, 20u, 5u,  9u,  14u, 20u, 5u,  9u,  14u, 20u, 4u,  11u, 16u, 23u, 4u,  11u, 16u, 23u, 4u,  11u, 16u, 23u,
    4u,  11u, 16u, 23u, 6u,  10u, 15u, 21u, 6u,  10u, 15u, 21u, 6u,  10u, 15u, 21u, 6u,  10u, 15u, 21u,
};

uint32_t Md5RotateLeft(uint32_t Value, uint32_t Bits) {
    uint32_t Mul = 1;
    for (uint32_t I = 0; Bits > I; ++I) Mul *= 2;
    uint32_t Div = 1;
    for (uint32_t I = 0; 32u - Bits > I; ++I) Div *= 2;
    return Value * Mul + Value / Div;
}

void Md5Block(uint32_t State[4], const uint8_t* Chunk) {
    uint32_t M[16];
    for (size_t I = 0; 16 > I; ++I) M[I] = ReadLe32(Chunk + I * 4);
    uint32_t A = State[0];
    uint32_t B = State[1];
    uint32_t C = State[2];
    uint32_t D = State[3];
    for (size_t I = 0; 64 > I; ++I) {
        uint32_t F = 0;
        size_t G = 0;
        if (16 > I) {
            F = (B & C) | ((~B) & D);
            G = I;
        } else if (32 > I) {
            F = (D & B) | ((~D) & C);
            G = (5 * I + 1) % 16;
        } else if (48 > I) {
            F = B ^ C ^ D;
            G = (3 * I + 5) % 16;
        } else {
            F = C ^ (B | (~D));
            G = (7 * I) % 16;
        }
        const uint32_t Temp = D;
        D = C;
        C = B;
        B = B + Md5RotateLeft(A + F + Md5K[I] + M[G], Md5S[I]);
        A = Temp;
    }
    State[0] += A;
    State[1] += B;
    State[2] += C;
    State[3] += D;
}

} // namespace Detail

void Md5Digest(const uint8_t* Data, size_t Size, uint8_t Out[16]) {
    uint32_t State[4] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u};
    const uint64_t BitLen = uint64_t(Size) * 8u;
    const size_t PaddedSize = ((Size + 9 + 63) / 64) * 64;
    uint8_t* Padded = (uint8_t*)std::malloc(PaddedSize);
    if (!Padded) {
        std::memset(Out, 0, 16);
        return;
    }
    if (Size > 0) std::memcpy(Padded, Data, Size);
    Padded[Size] = 0x80u;
    std::memset(Padded + Size + 1, 0, PaddedSize - Size - 1);
    for (size_t I = 0; 8 > I; ++I) Padded[PaddedSize - 8 + I] = uint8_t((BitLen >> (I * 8)) & 0xFFu);
    for (size_t Offset = 0; PaddedSize > Offset; Offset += 64) Detail::Md5Block(State, Padded + Offset);
    std::free(Padded);
    for (size_t I = 0; 4 > I; ++I) WriteLe32(Out + I * 4, State[I]);
}

void HmacMd5(const uint8_t* Key, size_t KeySize, const uint8_t* Data, size_t Size, uint8_t Out[16]) {
    uint8_t KeyBlock[64] = {};
    if (KeySize > 64) {
        Md5Digest(Key, KeySize, KeyBlock);
    } else if (KeySize > 0) {
        std::memcpy(KeyBlock, Key, KeySize);
    }
    uint8_t* Inner = (uint8_t*)std::malloc(64 + Size);
    if (!Inner) {
        std::memset(Out, 0, 16);
        return;
    }
    for (size_t I = 0; 64 > I; ++I) Inner[I] = uint8_t(KeyBlock[I] ^ 0x36u);
    if (Size > 0) std::memcpy(Inner + 64, Data, Size);
    uint8_t InnerHash[16];
    Md5Digest(Inner, 64 + Size, InnerHash);
    std::free(Inner);
    uint8_t Outer[80];
    for (size_t I = 0; 64 > I; ++I) Outer[I] = uint8_t(KeyBlock[I] ^ 0x5Cu);
    std::memcpy(Outer + 64, InnerHash, 16);
    Md5Digest(Outer, 80, Out);
}

void FillRandomBytes(uint8_t* Out, size_t Size) {
    std::random_device Device;
    for (size_t I = 0; Size > I; ++I) Out[I] = uint8_t(Device() & 0xFFu);
}

Rc4Cipher::Rc4Cipher(const uint8_t* Key, size_t KeySize) {
    for (size_t I = 0; 256 > I; ++I) State[I] = uint8_t(I);
    if (KeySize == 0 || !Key) return;
    uint8_t J = 0;
    for (size_t I = 0; 256 > I; ++I) {
        J = uint8_t(J + State[I] + Key[I % KeySize]);
        const uint8_t Tmp = State[I];
        State[I] = State[J];
        State[J] = Tmp;
    }
}

void Rc4Cipher::Transform(uint8_t* Data, size_t Size) {
    for (size_t N = 0; Size > N; ++N) {
        ++IndexI;
        IndexJ = uint8_t(IndexJ + State[IndexI]);
        const uint8_t Tmp = State[IndexI];
        State[IndexI] = State[IndexJ];
        State[IndexJ] = Tmp;
        Data[N] = uint8_t(Data[N] ^ State[uint8_t(State[IndexI] + State[IndexJ])]);
    }
}

std::string Sha256Hex(std::string_view Data) {
    return Sha256Hex(reinterpret_cast<const uint8_t*>(Data.data()), Data.size());
}

} // namespace SplatPortEngine::Utils
