#include "Runtime/Gx2/FrameInterpDetail.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Ui/DisplaySettings.hpp"

#include <cstring>

namespace SplatPortEngine::Renderer::Gx2::Detail {

FrameInterpState& InterpState() {
    static FrameInterpState S;
    return S;
}

void RotateInterpFrame() {
    auto& S = InterpState();
    std::swap(S.Last, S.Cur);
    S.Cur->Clear();
    S.Occurrences.clear();
    S.CurUnitIndex = UINT32_MAX;
    S.FrameBroken = false;
}

} // namespace SplatPortEngine::Renderer::Gx2::Detail

namespace SplatPortEngine::Renderer::Gx2::FrameInterp {

void SetWanted(bool Wanted) {
    Detail::InterpState().Wanted.store(Wanted && IsModeEnabled(), std::memory_order_relaxed);
}

bool IsModeEnabled() {
    const auto& Cfg = Ui::GetDisplayConfig();
    return Cfg.Fps120 || Cfg.Fps180;
}

void SetPlazaMode(bool Plaza) {
    Detail::InterpState().PlazaMode.store(Plaza, std::memory_order_relaxed);
}
bool IsPlazaMode() {
    return Detail::InterpState().PlazaMode.load(std::memory_order_relaxed);
}
void NoteFrameDraw() {
    Detail::InterpState().FrameDraws.fetch_add(1, std::memory_order_relaxed);
}
void SetQueryPollHook(void (*PollCompleted)()) {
    Detail::InterpState().PollQueries = PollCompleted;
}

void SetScanHoldHooks(void (*Hold)(unsigned ScanIndex), void (*PresentScan)(unsigned ScanIndex), void (*PresentHeld)(),
                      void (*KeepMid)(unsigned ScanIndex), void (*PresentMid)()) {
    auto& S = Detail::InterpState();
    S.Hold = Hold;
    S.PresentScan = PresentScan;
    S.PresentHeld = PresentHeld;
    S.KeepMid = KeepMid;
    S.PresentMid = PresentMid;
}

bool IsCapturing() {
    auto& S = Detail::InterpState();
    return !S.Replaying && S.Wanted.load(std::memory_order_relaxed);
}

bool IsReplaying() {
    return Detail::InterpState().Replaying;
}

void KeepWork(std::unique_ptr<AsyncWork> Work) {
    auto& S = Detail::InterpState();
    if (!Work || !IsCapturing() || !Work->Replayable() || S.FrameBroken) return;
    S.CapturedWorks.push_back(std::move(Work));
    if (S.CapturedWorks.size() > 400000) {
        S.CapturedWorks.clear();
        S.FrameBroken = true;
    }
}

void BeginDrawUnit(uint64_t Key, bool Transparent) {
    auto& S = Detail::InterpState();
    const uint64_t Full = Detail::MixKey(Key, ++S.Occurrences[Key]);
    if (S.Replaying) {
        S.ReplayCur = nullptr;
        S.ReplayPrev = nullptr;
        if (const auto It = S.Cur->ByKey.find(Full); It != S.Cur->ByKey.end()) {
            S.ReplayCur = &S.Cur->Units[It->second];
            S.ReplayPrev = Detail::MatchPrevUnit(*S.Cur, *S.Last, *S.ReplayCur);
        }
        return;
    }
    S.CurUnitIndex = UINT32_MAX;
    if (!IsCapturing()) return;
    S.CurUnitIndex = static_cast<uint32_t>(S.Cur->Units.size());
    S.Cur->ByKey.emplace(Full, S.CurUnitIndex);
    S.Cur->Occurrences[Key] = S.Occurrences[Key];
    Detail::FrameUnit Unit{};
    Unit.Key = Full;
    Unit.Base = Key;
    Unit.Transparent = Transparent;
    S.Cur->Units.push_back(Unit);
}

bool IsReplayDrawKnown() {
    return Detail::InterpState().ReplayCur != nullptr;
}

void AddBusyNs(uint64_t Ns) {
    auto& S = Detail::InterpState();
    if (!S.Replaying) S.FrameBusyNs += Ns;
}

void RecordUniformWords(unsigned Stage, const void* Data, size_t Size) {
    auto& S = Detail::InterpState();
    if (S.CurUnitIndex == UINT32_MAX || S.Replaying || Stage > 1) return;
    auto& Unit = S.Cur->Units[S.CurUnitIndex];
    Unit.UfOffset[Stage] = S.Cur->Put(Data, Size);
    Unit.UfSize[Stage] = static_cast<uint32_t>(Size);
    Unit.HasUf[Stage] = true;
}

void RecordUniformBank(unsigned Stage, unsigned Bank, const void* Data, size_t Size) {
    auto& S = Detail::InterpState();
    if (S.CurUnitIndex == UINT32_MAX || S.Replaying || Stage > 1 || Bank > 15) return;
    auto& Unit = S.Cur->Units[S.CurUnitIndex];
    Unit.BankOffset[Stage][Bank] = S.Cur->Put(Data, Size);
    Unit.BankSize[Stage][Bank] = static_cast<uint32_t>(Size);
    Unit.BankMask[Stage] |= 1u << Bank;
}

void BeginPresent() {}
void BeforeQueueItem() {}

bool ReplayUniformWords(unsigned Stage, void* OutData, size_t Size) {
    auto& S = Detail::InterpState();
    if (!S.Replaying || !S.ReplayCur || Stage > 1 || !S.ReplayCur->HasUf[Stage] || S.ReplayCur->UfSize[Stage] != Size) {
        return false;
    }
    const uint8_t* CurBytes = S.Cur->Bytes.data() + S.ReplayCur->UfOffset[Stage];
    if (S.ReplayPrev && S.ReplayPrev->HasUf[Stage] && S.ReplayPrev->UfSize[Stage] == Size) {
        Detail::BlendMatrixBytes(S.Last->Bytes.data() + S.ReplayPrev->UfOffset[Stage], CurBytes,
                                 static_cast<uint8_t*>(OutData), Size, true, S.BlendT, S.BlendedMatrices,
                                 S.JumpedMatrices);
    } else {
        std::memcpy(OutData, CurBytes, Size);
    }
    return true;
}

const uint8_t* ReplayUniformBank(unsigned Stage, unsigned Bank, size_t Size) {
    auto& S = Detail::InterpState();
    if (!S.Replaying || !S.ReplayCur || Stage > 1 || Bank > 15 || !(S.ReplayCur->BankMask[Stage] >> Bank & 1u) ||
        S.ReplayCur->BankSize[Stage][Bank] != Size) {
        return nullptr;
    }
    const uint8_t* CurBytes = S.Cur->Bytes.data() + S.ReplayCur->BankOffset[Stage][Bank];
    S.BlendScratch.resize(Size);
    if (S.ReplayPrev && (S.ReplayPrev->BankMask[Stage] >> Bank & 1u) && S.ReplayPrev->BankSize[Stage][Bank] == Size) {
        Detail::BlendMatrixBytes(S.Last->Bytes.data() + S.ReplayPrev->BankOffset[Stage][Bank], CurBytes,
                                 S.BlendScratch.data(), Size, false, S.BlendT, S.BlendedMatrices, S.JumpedMatrices);
    } else {
        std::memcpy(S.BlendScratch.data(), CurBytes, Size);
    }
    return S.BlendScratch.data();
}

} // namespace SplatPortEngine::Renderer::Gx2::FrameInterp
