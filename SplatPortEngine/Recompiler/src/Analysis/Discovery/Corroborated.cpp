#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include "Ppc/Decoder.hpp"
#include <algorithm>
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Analysis {

using Ppc::Mnemonic;

void FunctionDiscovery::ScanCorroboratedEntries() {
    if (Config.AnalyzerEntries.empty() && !Config.DiscoverReferencedEntries) return;

    std::set<uint32_t> Referenced;
    for (const auto& R : Module.Relocations) {
        if (R.Type != Core::Elf::RPpcAddr32 && R.Type != Core::Elf::RPpcAddr16Ha && R.Type != Core::Elf::RPpcAddr16Hi &&
            R.Type != Core::Elf::RPpcAddr16Lo)
            continue;
        const auto Value = Detail::RelocTarget(Module, R);
        if (Value && IsValidCodeAddr(*Value)) Referenced.insert(*Value);
    }

    std::unordered_map<uint32_t, std::vector<std::pair<uint32_t, bool>>> Incoming;
    for (const auto& S : Module.Sections) {
        if (!S.IsAllocated()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= S.Data.size(); Off += 4) {
            const uint32_t Pc = S.Address + Off;
            const auto Word = Module.ReadWord(Pc);
            if (!Word) continue;
            if (!S.IsExecutable()) {
                if (IsValidCodeAddr(*Word)) Referenced.insert(*Word);
            } else if (((*Word >> 26) == 18 || (*Word >> 26) == 16) && !(*Word & 1u)) {
                if (auto Branch = Ppc::Decode(*Word, Pc))
                    Incoming[Branch->Target].push_back({Pc, Branch->MnemonicKind == Mnemonic::B});
            }
        }
    }

    auto Boundary = [&](uint32_t Entry) {
        const auto Word = Entry >= 4 ? Module.ReadWord(Entry - 4) : std::nullopt;
        const auto Prev = Word ? Ppc::Decode(*Word, Entry - 4) : std::nullopt;
        return Prev && !Prev->Lk &&
               (Prev->MnemonicKind == Mnemonic::Blr || Prev->MnemonicKind == Mnemonic::B ||
                Prev->MnemonicKind == Mnemonic::Ba || (Prev->MnemonicKind == Mnemonic::Bctr && (Prev->Bo & ~1u) == 20));
    };

    auto CrossFunction = [&](uint32_t Source, uint32_t Addr) {
        const uint32_t Low = std::min(Source, Addr), High = std::max(Source, Addr);
        for (auto Entry = Candidates.upper_bound(Low); Entry != Candidates.end() && *Entry <= High; ++Entry) {
            if (*Entry != Addr && (Source > Addr || *Entry < Addr) && Boundary(*Entry)) return true;
        }
        return false;
    };

    auto CorroborationCandidates = Config.AnalyzerEntries;
    if (Config.DiscoverReferencedEntries) CorroborationCandidates.insert(Referenced.begin(), Referenced.end());

    for (uint32_t Addr : CorroborationCandidates) {
        if (Candidates.contains(Addr) || Addr < 4 || !IsValidCodeAddr(Addr)) continue;

        const auto Sources = Incoming.find(Addr);
        bool TailOnly = false;
        if (Sources != Incoming.end()) {
            TailOnly = std::all_of(Sources->second.begin(), Sources->second.end(), [&](const auto& Source) {
                return Source.second && CrossFunction(Source.first, Addr);
            });
            if (!TailOnly) continue;
        } else if (!Referenced.contains(Addr)) {
            continue;
        }

        const auto Word = Module.ReadWord(Addr - 4);
        const auto Previous = Word ? Ppc::Decode(*Word, Addr - 4) : std::nullopt;
        if (!Previous || Previous->Lk) continue;
        const bool Separated = Previous->MnemonicKind == Mnemonic::Blr || Previous->MnemonicKind == Mnemonic::B ||
                               Previous->MnemonicKind == Mnemonic::Ba ||
                               (Previous->MnemonicKind == Mnemonic::Bctr && (Previous->Bo & ~1u) == 20);
        if (!Separated) continue;

        AddCandidate(Addr, {});
        if (TailOnly) CrossFunctionTails.insert(Addr);
        ++StatsValue.FromCorroboratedEntries;
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
