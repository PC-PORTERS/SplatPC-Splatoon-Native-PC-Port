#include "Mods/Trampoline.hpp"
#include "Mods/TrampolineDetail.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace SplatPortEngine::Runtime::Mods {

#if defined(__x86_64__) || defined(_M_X64)

namespace Detail = TrampolineDetail;

static bool EmitTrampolineAndRelay(uint8_t* Src, size_t StolenLen, bool TerminatedEarly, void* Detour,
                                   void** OutTrampoline, uint8_t** OutRelay) {
    struct Step {
        size_t SrcOff;
        Detail::DecodedInstr D;
    };
    std::vector<Step> Steps;
    size_t Offset = 0;
    while (Offset < StolenLen) {
        const auto D = Detail::DecodeX64Instr(Src + Offset, StolenLen - Offset);
        if (!D.Valid) return false;
        Steps.push_back({Offset, D});
        Offset += D.Len;
    }

    size_t EstSize = TerminatedEarly ? 0u : 14u;
    for (const auto& S : Steps) {
        if (S.D.Kind == Detail::RelocKind::Rel8Jmp)
            EstSize += 5u;
        else if (S.D.Kind == Detail::RelocKind::Rel8Jcc)
            EstSize += 6u;
        else
            EstSize += S.D.Len;
    }

    uint8_t* Mem = Detail::AllocExecBytes(Src, EstSize);
    uint8_t* Relay = Detail::AllocExecBytes(Src, 14u);
    if (!Mem || !Relay || !Detail::InRel32Range(Src + Detail::PatchSize, Relay)) return false;

    std::vector<uint8_t> Code;
    Code.reserve(EstSize);
    for (const auto& S : Steps) {
        const uint8_t* OldIns = Src + S.SrcOff;
        const size_t DstOff = Code.size();
        if (S.D.Kind == Detail::RelocKind::RipDisp32 || S.D.Kind == Detail::RelocKind::Rel32) {
            Code.insert(Code.end(), OldIns, OldIns + S.D.Len);
            int32_t OldDisp = 0;
            std::memcpy(&OldDisp, OldIns + S.D.DispOffset, 4);
            const uint8_t* AbsTarget = OldIns + S.D.Len + OldDisp;
            const uint8_t* NewEnd = Mem + DstOff + S.D.Len;
            if (!Detail::InRel32Range(NewEnd, AbsTarget)) return false;
            const int32_t NewDisp = int32_t(reinterpret_cast<intptr_t>(AbsTarget) - reinterpret_cast<intptr_t>(NewEnd));
            std::memcpy(Code.data() + DstOff + S.D.DispOffset, &NewDisp, 4);
        } else if (S.D.Kind == Detail::RelocKind::Rel8Jmp || S.D.Kind == Detail::RelocKind::Rel8Jcc) {
            const int8_t OldDisp = static_cast<int8_t>(OldIns[S.D.DispOffset]);
            const uint8_t* AbsTarget = OldIns + S.D.Len + OldDisp;
            const size_t InsLen = (S.D.Kind == Detail::RelocKind::Rel8Jmp) ? 5u : 6u;
            const uint8_t* NewEnd = Mem + DstOff + InsLen;
            if (!Detail::InRel32Range(NewEnd, AbsTarget)) return false;
            const int32_t NewDisp = int32_t(reinterpret_cast<intptr_t>(AbsTarget) - reinterpret_cast<intptr_t>(NewEnd));
            if (S.D.Kind == Detail::RelocKind::Rel8Jmp)
                Code.push_back(0xE9);
            else {
                Code.push_back(0x0F);
                Code.push_back(uint8_t(0x80u | S.D.JccCc));
            }
            const size_t P = Code.size();
            Code.resize(P + 4u);
            std::memcpy(Code.data() + P, &NewDisp, 4);
        } else {
            Code.insert(Code.end(), OldIns, OldIns + S.D.Len);
        }
    }
    if (!TerminatedEarly) Detail::WriteAbsJump(Code, Src + StolenLen);
    std::memcpy(Mem, Code.data(), Code.size());

    std::vector<uint8_t> RelayCode;
    RelayCode.reserve(14u);
    Detail::WriteAbsJump(RelayCode, Detour);
    std::memcpy(Relay, RelayCode.data(), RelayCode.size());
#if !defined(_WIN32)
    __builtin___clear_cache(reinterpret_cast<char*>(Mem), reinterpret_cast<char*>(Mem + Code.size()));
    __builtin___clear_cache(reinterpret_cast<char*>(Relay), reinterpret_cast<char*>(Relay + RelayCode.size()));
#endif
    *OutTrampoline = Mem;
    *OutRelay = Relay;
    return true;
}

bool InstallNativeTrampoline(void* Target, void* Detour, void** OutTrampoline, uint64_t* OutId) {
    if (!Target || !Detour || !OutTrampoline || !OutId) return false;
    std::lock_guard Lock(Detail::TrampolineMutex());
    auto* Src = static_cast<uint8_t*>(Target);
    size_t Stolen = 0;
    bool TerminatedEarly = false;
    while (Stolen < Detail::PatchSize) {
        const auto D = Detail::DecodeX64Instr(Src + Stolen, 32u - Stolen);
        if (!D.Valid) return false;
        Stolen += D.Len;
        if (D.Terminator && Stolen < Detail::PatchSize) {
            bool AllPad = true;
            for (size_t K = Stolen; K < Detail::PatchSize; ++K) AllPad &= (Src[K] == 0xCCu || Src[K] == 0x90u);
            if (!AllPad) return false;
            TerminatedEarly = true;
            break;
        }
        if (Stolen > sizeof(Detail::ActiveTrampoline::SavedBytes)) return false;
    }

    const size_t PatchLen = std::max(Stolen, Detail::PatchSize);
    if (PatchLen > sizeof(Detail::ActiveTrampoline::SavedBytes)) return false;

    void* Trampoline = nullptr;
    uint8_t* Relay = nullptr;
    if (!EmitTrampolineAndRelay(Src, Stolen, TerminatedEarly, Detour, &Trampoline, &Relay)) return false;

    Detail::ActiveTrampoline Record{};
    Record.Id = Detail::AllocateTrampolineId();
    Record.Target = Src;
    Record.PatchLen = PatchLen;
    Record.Trampoline = Trampoline;
    std::memcpy(Record.SavedBytes, Src, PatchLen);

    uint8_t Patch[32]{};
    Patch[0] = 0xE9;
    const int32_t Rel =
        int32_t(reinterpret_cast<intptr_t>(Relay) - reinterpret_cast<intptr_t>(Src + Detail::PatchSize));
    std::memcpy(Patch + 1, &Rel, 4);
    for (size_t I = Detail::PatchSize; I < PatchLen; ++I) Patch[I] = 0x90u;
    if (!Detail::WriteCodeBytes(Src, Patch, PatchLen)) return false;

    Detail::ActiveTrampolines().push_back(Record);
    *OutTrampoline = Trampoline;
    *OutId = Record.Id;
    return true;
}

bool RemoveNativeTrampoline(uint64_t Id) {
    if (!Id) return false;
    std::lock_guard Lock(Detail::TrampolineMutex());
    auto& List = Detail::ActiveTrampolines();
    for (size_t I = 0; I < List.size(); ++I) {
        if (List[I].Id == Id) {
            if (!Detail::WriteCodeBytes(List[I].Target, List[I].SavedBytes, List[I].PatchLen)) return false;
            List.erase(List.begin() + ptrdiff_t(I));
            return true;
        }
    }
    return false;
}

#else
bool InstallNativeTrampoline(void*, void*, void**, uint64_t*) {
    return false;
}
bool RemoveNativeTrampoline(uint64_t) {
    return false;
}
#endif

} // namespace SplatPortEngine::Runtime::Mods
