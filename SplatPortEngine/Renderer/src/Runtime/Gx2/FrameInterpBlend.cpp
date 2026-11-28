#include "Runtime/Gx2/FrameInterpDetail.hpp"
#include "Utils/Binary.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Renderer::Gx2::Detail {

using Utils::ByteSwap32;
using Utils::ReadBe32;
using Utils::ReadLe32;

static bool PlausibleFloat(float Value) {
    if (!std::isfinite(Value)) return false;
    const float Abs = std::fabs(Value);
    return Abs == 0.0f || (Abs > 1e-20f && Abs < 1e20f);
}

static float BitsToFloat(uint32_t Bits) {
    float Value = 0.0f;
    std::memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static uint32_t FloatToBits(float Value) {
    uint32_t Bits = 0;
    std::memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static bool Vec3Ok(const float* Vec, float& OutNorm) {
    for (int I = 0; I < 4; ++I) {
        if (!PlausibleFloat(Vec[I])) return false;
    }
    OutNorm = Utils::Length3(Vec);
    return OutNorm > 1e-6f && OutNorm < 1e7f;
}

static bool IsMatrix3x4(const float* Mat) {
    float N0 = 0.0f;
    float N1 = 0.0f;
    float N2 = 0.0f;
    if (!Vec3Ok(Mat, N0) || !Vec3Ok(Mat + 4, N1) || !Vec3Ok(Mat + 8, N2)) return false;
    auto Ortho = [](const float* A, const float* B, float Na, float Nb) {
        return std::fabs(Utils::Dot3(A, B)) <= 0.02f * Na * Nb;
    };
    return Ortho(Mat, Mat + 4, N0, N1) && Ortho(Mat, Mat + 8, N0, N2) && Ortho(Mat + 4, Mat + 8, N1, N2);
}

static bool Vec4Ok(const float* Vec) {
    for (int I = 0; I < 4; ++I) {
        if (!PlausibleFloat(Vec[I])) return false;
    }
    return true;
}

static bool ParallelVec3(const float* X, const float* Y) {
    const float Nx = Utils::Length3(X);
    const float Ny = Utils::Length3(Y);
    if (Nx < 1e-6f || Ny < 1e-6f) return false;
    return std::fabs(Utils::Dot3(X, Y)) >= 0.98f * Nx * Ny;
}

static bool TransformJump(const float* A, const float* B) {
    for (int Row = 0; Row < 3; ++Row) {
        const float* X = A + Row * 4;
        const float* Y = B + Row * 4;
        if (Utils::Distance3(X, Y) > 0.35f * std::max(Utils::Length3(X), Utils::Length3(Y))) return true;
    }
    const float PosA[3]{A[3], A[7], A[11]};
    const float PosB[3]{B[3], B[7], B[11]};
    const float Dt = Utils::Distance3(PosA, PosB);
    return Dt > 0.05f && Dt > 0.25f * std::max(Utils::Length3(PosA), Utils::Length3(PosB));
}

uint32_t FrameRecord::Put(const void* Data, size_t Size) {
    const uint32_t Offset = static_cast<uint32_t>(Bytes.size());
    const auto* Ptr = static_cast<const uint8_t*>(Data);
    Bytes.insert(Bytes.end(), Ptr, Ptr + Size);
    return Offset;
}

uint64_t NowNs() {
    using Clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}

uint64_t MixKey(uint64_t Hash, uint64_t Value) {
    Hash ^= Value + Utils::GoldenRatio64 + (Hash << 6) + (Hash >> 2);
    return Utils::Avalanche64(Hash);
}

void BlendMatrixBytes(const uint8_t* Prev, const uint8_t* Cur, uint8_t* Out, size_t Size, bool HostOrder, float BlendT,
                      uint32_t& OutBlendedMatrices, uint32_t& OutJumpedMatrices) {
    std::memcpy(Out, Cur, Size);
    if (std::memcmp(Prev, Cur, Size) == 0) return;

    const size_t Rows = Size / 16;
    auto ReadFloat = [&](const uint8_t* Ptr) { return BitsToFloat(HostOrder ? ReadLe32(Ptr) : ReadBe32(Ptr)); };
    auto LoadRows = [&](const uint8_t* Base, size_t Row, size_t Count, float* Dst) {
        for (size_t I = 0; I < Count * 4; ++I) Dst[I] = ReadFloat(Base + Row * 16 + I * 4);
    };
    auto PutFloat = [&](size_t Word, float Value) {
        const uint32_t W = HostOrder ? FloatToBits(Value) : ByteSwap32(FloatToBits(Value));
        std::memcpy(Out + Word * 4, &W, sizeof(W));
    };

    for (size_t Row = 0; Row < Rows;) {
        if (std::memcmp(Prev + Row * 16, Cur + Row * 16, 16) == 0) {
            ++Row;
            continue;
        }
        size_t Next = Row + 1;
        const size_t MinStart = Row >= 3 ? Row - 3 : 0;
        for (size_t Start = MinStart; Start <= Row && Start + 3 <= Rows; ++Start) {
            float A[16]{};
            float B[16]{};
            const size_t Avail = std::min<size_t>(4, Rows - Start);
            LoadRows(Prev, Start, Avail, A);
            LoadRows(Cur, Start, Avail, B);
            if (!IsMatrix3x4(A) || !IsMatrix3x4(B)) continue;

            // Only include row 4 if it acts like a projection w-row parallel to row 3.
            size_t Words = 12;
            if (Avail == 4 && Vec4Ok(A + 12) && Vec4Ok(B + 12) && ParallelVec3(A + 8, A + 12) &&
                ParallelVec3(B + 8, B + 12)) {
                Words = 16;
            }
            if (TransformJump(A, B)) {
                ++OutJumpedMatrices;
                Next = std::max(Next, Start + Words / 4);
                break;
            }
            ++OutBlendedMatrices;
            for (size_t K = 0; K < Words; ++K) {
                if (A[K] != B[K]) PutFloat(Start * 4 + K, A[K] + (B[K] - A[K]) * BlendT);
            }
            Next = std::max(Next, Start + Words / 4);
            break;
        }
        Row = Next;
    }
}

double UnitDistance(const FrameRecord& ARecord, const FrameUnit& A, const FrameRecord& BRecord, const FrameUnit& B) {
    double Total = 0.0;
    auto AddRange = [&](const uint8_t* Pa, const uint8_t* Pb, size_t Size, bool HostOrder) {
        Size = std::min<size_t>(Size, 256);
        for (size_t I = 0; I + 4 <= Size; I += 4) {
            const uint32_t Wa = HostOrder ? ReadLe32(Pa + I) : ReadBe32(Pa + I);
            const uint32_t Wb = HostOrder ? ReadLe32(Pb + I) : ReadBe32(Pb + I);
            if (Wa == Wb) continue;
            const float Fa = BitsToFloat(Wa);
            const float Fb = BitsToFloat(Wb);
            Total += (PlausibleFloat(Fa) && PlausibleFloat(Fb)) ? std::min(1000.0, double(std::fabs(Fa - Fb))) : 1.0;
        }
    };
    for (unsigned Stage = 0; Stage < 2; ++Stage) {
        if (A.HasUf[Stage] && B.HasUf[Stage] && A.UfSize[Stage] == B.UfSize[Stage]) {
            AddRange(ARecord.Bytes.data() + A.UfOffset[Stage], BRecord.Bytes.data() + B.UfOffset[Stage],
                     A.UfSize[Stage], true);
        }
        for (uint32_t Mask = A.BankMask[Stage] & B.BankMask[Stage]; Mask != 0; Mask &= Mask - 1) {
            const unsigned Bank = static_cast<unsigned>(std::countr_zero(Mask));
            if (A.BankSize[Stage][Bank] == B.BankSize[Stage][Bank]) {
                AddRange(ARecord.Bytes.data() + A.BankOffset[Stage][Bank],
                         BRecord.Bytes.data() + B.BankOffset[Stage][Bank], A.BankSize[Stage][Bank], false);
            }
        }
    }
    return Total;
}

const FrameUnit* MatchPrevUnit(const FrameRecord& Cur, const FrameRecord& Last, const FrameUnit& Unit) {
    const auto PrevIt = Last.Occurrences.find(Unit.Base);
    if (PrevIt == Last.Occurrences.end()) return nullptr;
    const uint32_t Count = PrevIt->second;
    auto UnitOf = [&](uint32_t Occurrence) -> const FrameUnit* {
        const auto It = Last.ByKey.find(MixKey(Unit.Base, Occurrence));
        return It != Last.ByKey.end() ? &Last.Units[It->second] : nullptr;
    };
    if (Count == 1) return UnitOf(1);
    if (Count > 48) return nullptr;

    const FrameUnit* BestUnit = nullptr;
    double BestDist = 1e300;
    for (uint32_t Occ = 1; Occ <= Count && BestDist > 0.0; ++Occ) {
        if (const FrameUnit* Candidate = UnitOf(Occ)) {
            const double D = UnitDistance(Cur, Unit, Last, *Candidate);
            if (D < BestDist) {
                BestDist = D;
                BestUnit = Candidate;
            }
        }
    }
    return (Count > 8 && BestDist >= 2.0) ? nullptr : BestUnit;
}

} // namespace SplatPortEngine::Renderer::Gx2::Detail
