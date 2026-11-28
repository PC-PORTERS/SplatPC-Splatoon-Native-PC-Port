#include "Core/Relocation.hpp"
#include "Core/ElfConstants.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Recompiler::Core::Relocation {

const char* RelocTypeName(uint32_t Type) noexcept {
    switch (Type) {
    case Elf::RPpcNone: return "R_PPC_NONE";
    case Elf::RPpcAddr32: return "R_PPC_ADDR32";
    case Elf::RPpcAddr24: return "R_PPC_ADDR24";
    case Elf::RPpcAddr16: return "R_PPC_ADDR16";
    case Elf::RPpcAddr16Lo: return "R_PPC_ADDR16_LO";
    case Elf::RPpcAddr16Hi: return "R_PPC_ADDR16_HI";
    case Elf::RPpcAddr16Ha: return "R_PPC_ADDR16_HA";
    case Elf::RPpcRel24: return "R_PPC_REL24";
    case Elf::RPpcRel14: return "R_PPC_REL14";
    case Elf::RPpcRel32: return "R_PPC_REL32";
    case Elf::RPpcRelative: return "R_PPC_RELATIVE";
    case Elf::RPpcJmpSlot: return "R_PPC_JMP_SLOT";
    case Elf::RPpcGlobDat: return "R_PPC_GLOB_DAT";
    case Elf::RPpcEmbSda21: return "R_PPC_EMB_SDA21";
    case Elf::RPpcEmbRelsda: return "R_PPC_EMB_RELSDA";
    default: return "R_PPC_UNKNOWN";
    }
}

namespace Detail {

uint32_t ReadBe32(const std::vector<uint8_t>& Data, uint32_t Offset) {
    return (uint32_t(Data[Offset]) << 24) | (uint32_t(Data[Offset + 1]) << 16) | (uint32_t(Data[Offset + 2]) << 8) |
           uint32_t(Data[Offset + 3]);
}

} // namespace Detail

RelocationProcessor::RelocationProcessor(SymbolResolver ResolverIn, Config ConfigIn) noexcept
    : Resolver(std::move(ResolverIn)), Cfg(ConfigIn) {}

bool RelocationProcessor::Process(Rpx::RpxModule& Module) {
    bool Ok = true;
    for (const auto& Reloc : Module.Relocations) {
        uint32_t SymVal = 0;
        if (Reloc.SymIndex < Module.Symbols.size()) {
            SymVal = Module.Symbols[Reloc.SymIndex].Address;
        } else if (Reloc.SymName && Resolver) {
            if (const auto Resolved = Resolver("", *Reloc.SymName)) {
                SymVal = *Resolved;
            } else {
                ++StatCounts.SkippedUnresolved;
                if (!Cfg.IgnoreUnresolvedSymbols) {
                    Utils::TraceLog(Utils::LogLevel::Error, "Reloc", "Unresolved symbol: %s", Reloc.SymName->c_str());
                    Ok = false;
                }
                continue;
            }
        }

        Rpx::RpxSection* TargetSec = nullptr;
        for (auto& Sec : Module.Sections) {
            if (Sec.Contains(Reloc.Offset)) {
                TargetSec = &Sec;
                break;
            }
        }
        if (!TargetSec) {
            if (!Cfg.IgnoreUnknownTypes) {
                Utils::TraceLog(Utils::LogLevel::Warning, "Reloc", "Relocation at %s targets unmapped address",
                                Utils::FormatHex32(Reloc.Offset).c_str());
            }
            continue;
        }

        const auto Result = Apply(Reloc.Type, Reloc.Offset, SymVal, Reloc.Addend, TargetSec->Data, TargetSec->Address);
        if (!Result.Ok()) {
            if (Result.Status == RelocStatus::UnknownType) {
                ++StatCounts.SkippedUnknown;
                if (!Cfg.IgnoreUnknownTypes)
                    Utils::TraceLog(Utils::LogLevel::Warning, "Reloc", "%s", Result.Message.c_str());
            } else {
                ++StatCounts.Errors;
                Utils::TraceLog(Utils::LogLevel::Error, "Reloc", "%s", Result.Message.c_str());
                Ok = false;
            }
        } else {
            ++StatCounts.Applied;
        }
    }
    return Ok;
}

RelocResult RelocationProcessor::Apply(uint32_t Type, uint32_t Offset, uint32_t SymValue, int32_t Addend,
                                       std::vector<uint8_t>& Data, uint32_t BaseAddr) {
    const uint32_t LocalOff = Offset - BaseAddr;
    if (LocalOff + 4 > Data.size()) return {RelocStatus::WriteError, "Relocation offset out of section bounds"};

    const uint32_t S = SymValue;
    const int32_t A = Addend;
    const uint32_t P = Offset;

    switch (Type) {
    case Elf::RPpcNone: return {};
    case Elf::RPpcAddr32: PatchBe32(Data, LocalOff, S + A); return {};
    case Elf::RPpcAddr16Lo: PatchBe16(Data, LocalOff + 2, static_cast<uint16_t>((S + A) & 0xFFFFu)); return {};
    case Elf::RPpcAddr16Hi: PatchBe16(Data, LocalOff + 2, static_cast<uint16_t>((S + A) >> 16)); return {};
    case Elf::RPpcAddr16Ha:
        PatchBe16(Data, LocalOff + 2, static_cast<uint16_t>(((S + A + 0x8000u) >> 16) & 0xFFFFu));
        return {};
    case Elf::RPpcRel24: {
        const int32_t Disp = static_cast<int32_t>(S + A - P);
        if (Disp < -(1 << 25) || Disp > ((1 << 25) - 1)) {
            return {RelocStatus::OutOfRange, "R_PPC_REL24 displacement out of range"};
        }
        uint32_t Instr = Detail::ReadBe32(Data, LocalOff);
        Instr = (Instr & 0xFC000003u) | (static_cast<uint32_t>(Disp) & 0x03FFFFFCu);
        PatchBe32(Data, LocalOff, Instr);
        return {};
    }
    case Elf::RPpcRel32: PatchBe32(Data, LocalOff, static_cast<uint32_t>(S + A - P)); return {};
    case Elf::RPpcRelative: PatchBe32(Data, LocalOff, static_cast<uint32_t>(A)); return {};
    default: return {RelocStatus::UnknownType, std::string("Unsupported relocation type ") + RelocTypeName(Type)};
    }
}

void RelocationProcessor::PatchBe32(std::vector<uint8_t>& Data, uint32_t Offset, uint32_t Value) {
    Data[Offset] = static_cast<uint8_t>(Value >> 24);
    Data[Offset + 1] = static_cast<uint8_t>(Value >> 16);
    Data[Offset + 2] = static_cast<uint8_t>(Value >> 8);
    Data[Offset + 3] = static_cast<uint8_t>(Value);
}

void RelocationProcessor::PatchBe16(std::vector<uint8_t>& Data, uint32_t Offset, uint16_t Value) {
    Data[Offset] = static_cast<uint8_t>(Value >> 8);
    Data[Offset + 1] = static_cast<uint8_t>(Value);
}

} // namespace SplatPortEngine::Recompiler::Core::Relocation
