#pragma once

#include "Gx2/FrameInterp.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Detail {

struct FrameUnit {
    uint64_t Key{0};
    uint64_t Base{0};
    uint32_t UfOffset[2]{};
    uint32_t UfSize[2]{};
    uint32_t BankOffset[2][16]{};
    uint32_t BankSize[2][16]{};
    uint32_t BankMask[2]{};
    bool HasUf[2]{};
    bool Transparent{false};
};

struct FrameRecord {
    std::vector<FrameUnit> Units;
    std::vector<uint8_t> Bytes;
    std::unordered_map<uint64_t, uint32_t> ByKey;
    std::unordered_map<uint64_t, uint32_t> Occurrences;

    void Clear() {
        Units.clear();
        Bytes.clear();
        ByKey.clear();
        Occurrences.clear();
    }

    uint32_t Put(const void* Data, size_t Size);
};

struct FrameInterpState {
    void (*Hold)(unsigned){nullptr};
    void (*PresentScan)(unsigned){nullptr};
    void (*PresentHeld)(){nullptr};
    void (*KeepMid)(unsigned){nullptr};
    void (*PresentMid)(){nullptr};
    void (*PollQueries)(){nullptr};

    std::atomic<bool> Wanted{false};
    std::atomic<bool> PlazaMode{false};
    std::atomic<uint32_t> FrameDraws{0};

    FrameRecord Records[2];
    FrameRecord* Cur{&Records[0]};
    FrameRecord* Last{&Records[1]};
    std::unordered_map<uint64_t, uint32_t> Occurrences;
    uint32_t CurUnitIndex{UINT32_MAX};
    const FrameUnit* ReplayCur{nullptr};
    const FrameUnit* ReplayPrev{nullptr};

    std::vector<std::unique_ptr<Renderer::Gx2::AsyncWork>> CapturedWorks;
    std::vector<std::unique_ptr<Renderer::Gx2::AsyncWork>> ReplayWorks;
    bool Replaying{false};
    bool PendingReplay{false};
    bool FrameBroken{false};

    unsigned ScanIndex{0};
    bool Held{false};
    uint64_t HeldDueNs{0};
    bool Mid{false};
    uint64_t MidDueNs{0};
    uint64_t LastCompleteNs{0};
    double LastCompleteIntervalNs{0.0};
    double IntervalNs{16683333.0};
    uint64_t FrameBusyNs{0};
    double GameIntervalNs{0.0};
    double Ratio{1.0};
    double Credit{0.0};
    unsigned SlowFrames{0};
    unsigned AfterHitch{0};
    unsigned AfterLoad{0};
    unsigned ReplayCount{1};
    float BlendT{0.5f};
    uint32_t BlendedMatrices{0};
    uint32_t JumpedMatrices{0};
    std::vector<uint8_t> BlendScratch;
};

FrameInterpState& InterpState();
void RotateInterpFrame();
uint64_t NowNs();
uint64_t MixKey(uint64_t Hash, uint64_t Value);
double UnitDistance(const FrameRecord& ARecord, const FrameUnit& A, const FrameRecord& BRecord, const FrameUnit& B);
const FrameUnit* MatchPrevUnit(const FrameRecord& Cur, const FrameRecord& Last, const FrameUnit& Unit);

void BlendMatrixBytes(const uint8_t* Prev, const uint8_t* Cur, uint8_t* Out, size_t Size, bool HostOrder, float BlendT,
                      uint32_t& OutBlendedMatrices, uint32_t& OutJumpedMatrices);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Detail
