#include "Core/RpxLoader.hpp"
#include "Core/ElfSymbols.hpp"
#include <algorithm>
#include <cstring>
#include <set>

namespace SplatPortEngine::Recompiler::Core::Rpx {

bool RpxLoader::DecodeSymbols(const Elf::ElfImage& Image, RpxModule& Out) {
    const auto* Symtab = Image.SectionByName(".symtab");
    if (!Symtab) return true;

    const auto* Strtab = Image.SectionByName(".strtab");
    const char* Strings = Strtab ? reinterpret_cast<const char*>(Strtab->Data.data()) : nullptr;
    const size_t StrSize = Strtab ? Strtab->Data.size() : 0;
    const size_t SymCount = Symtab->Data.size() / sizeof(Elf::Elf32Sym);
    Out.Symbols.reserve(SymCount);

    for (size_t Index = 0; Index < SymCount; ++Index) {
        Elf::Elf32Sym RawSym{};
        std::memcpy(&RawSym, Symtab->Data.data() + Index * sizeof(Elf::Elf32Sym), sizeof(RawSym));

        RpxSymbol Sym;
        Sym.Address = RawSym.Value();
        Sym.Size = RawSym.Size();
        Sym.Binding = RawSym.Bind();
        Sym.Type = RawSym.Type();
        Sym.SectionIndex = RawSym.Shndx();

        const uint32_t NameOff = RawSym.Name();
        if (Strings && NameOff < StrSize) Sym.Name = Strings + NameOff;
        Out.Symbols.push_back(std::move(Sym));
    }
    return true;
}

bool RpxLoader::DecodeExports(const Elf::ElfImage& Image, RpxModule& Out) {
    for (const auto& Sec : Image.Sections) {
        if (Sec.Header.Type() != Elf::ShtRplExports || Sec.Data.size() < 8) continue;
        uint32_t RawCount = 0;
        std::memcpy(&RawCount, Sec.Data.data(), sizeof(RawCount));
        const uint32_t Count = Elf::FromBe(RawCount);
        const uint8_t* Ptr = Sec.Data.data() + 8;
        for (uint32_t Index = 0; Index < Count && (Ptr + 12) <= Sec.Data.data() + Sec.Data.size(); ++Index, Ptr += 12) {
            uint32_t Tls = 0, Addr = 0, NameOff = 0;
            std::memcpy(&Tls, Ptr, 4);
            std::memcpy(&Addr, Ptr + 4, 4);
            std::memcpy(&NameOff, Ptr + 8, 4);
            RpxExport Exp;
            Exp.TlsOffset = Elf::FromBe(Tls);
            Exp.Address = Elf::FromBe(Addr);
            NameOff = Elf::FromBe(NameOff);
            if (NameOff < Sec.Data.size()) Exp.Name = reinterpret_cast<const char*>(Sec.Data.data() + NameOff);
            Exp.IsData = (Exp.TlsOffset & 1u) != 0;
            Exp.TlsOffset &= ~1u;
            Out.Exports.push_back(std::move(Exp));
        }
    }
    return true;
}

std::optional<uint32_t> AddressTakenImportSlot(const RpxModule& Module, size_t SymIndex, uint32_t SymAddress) {
    std::set<uint16_t> Highs, Lows;
    for (const auto& Rel : Module.Relocations) {
        if (Rel.SymIndex != SymIndex || Rel.Addend != 0 || (Rel.Offset & 1u)) continue;
        const auto Word = Module.ReadWord(Rel.Offset & ~3u);
        if (!Word) continue;
        const uint16_t Half = (Rel.Offset & 2u) ? uint16_t(*Word) : uint16_t(*Word >> 16);
        if (Rel.Type == Elf::RPpcAddr16Ha)
            Highs.insert(Half);
        else if (Rel.Type == Elf::RPpcAddr16Lo)
            Lows.insert(Half);
    }
    if (Highs.size() != 1 || Lows.size() != 1) return std::nullopt;
    const uint32_t Slot = (uint32_t(*Highs.begin()) << 16) + uint32_t(int32_t(int16_t(*Lows.begin())));
    if (Slot == SymAddress) return std::nullopt;
    return Slot;
}

bool RpxLoader::DecodeImports(const Elf::ElfImage& Image, RpxModule& Out) {
    for (size_t SymIdx = 0; SymIdx < Out.Symbols.size(); ++SymIdx) {
        const auto& Sym = Out.Symbols[SymIdx];
        if (Sym.SectionIndex >= Image.Sections.size() || Sym.Type == Elf::SttSection || Sym.Name.empty()) continue;
        const auto& Sec = Image.Sections[Sym.SectionIndex];
        if (Sec.Header.Type() != Elf::ShtRplImports) continue;

        RpxImport Base;
        Base.Name = Sym.Name;
        Base.FromModule = Sec.Name.substr(9);
        Base.IsData = Sec.Name.starts_with(".dimport_");
        Base.StubAddress = Sym.Address;

        std::vector<uint32_t> Targets;
        if (!Base.IsData) {
            for (const auto& Rel : Out.Relocations) {
                if (Rel.SymIndex != SymIdx || Rel.Type != Elf::RPpcRel24) continue;
                const auto Word = Out.ReadWord(Rel.Offset);
                if (!Word || (*Word >> 26) != 18) continue;
                int32_t Displacement = static_cast<int32_t>(*Word & 0x03FFFFFCu);
                if (Displacement & 0x02000000) Displacement |= static_cast<int32_t>(0xFC000000u);
                const uint32_t Target = (*Word & 2u) ? static_cast<uint32_t>(Displacement)
                                                     : Rel.Offset + static_cast<uint32_t>(Displacement);
                if (std::find(Targets.begin(), Targets.end(), Target) == Targets.end()) Targets.push_back(Target);
            }
        }
        if (Targets.empty() && !Base.IsData) {
            if (const auto Slot = AddressTakenImportSlot(Out, SymIdx, Sym.Address)) Targets.push_back(*Slot);
        }
        if (Targets.empty()) {
            Out.Imports.push_back(Base);
        } else {
            for (uint32_t Target : Targets) {
                auto Imp = Base;
                Imp.StubAddress = Target;
                Out.Imports.push_back(std::move(Imp));
            }
        }
    }
    return true;
}

bool RpxLoader::DecodeRelocs(const Elf::ElfImage& Image, RpxModule& Out) {
    for (const auto& Sec : Image.Sections) {
        if (Sec.Header.Type() != Elf::ShtRela) continue;
        const size_t EntryCount = Sec.Data.size() / sizeof(Elf::Elf32Rela);
        for (size_t Index = 0; Index < EntryCount; ++Index) {
            Elf::Elf32Rela Raw{};
            std::memcpy(&Raw, Sec.Data.data() + Index * sizeof(Raw), sizeof(Raw));
            RpxReloc Rel;
            Rel.Offset = Raw.Offset();
            Rel.SymIndex = Raw.SymIndex();
            Rel.Type = Raw.RelocType();
            Rel.Addend = Raw.Addend();
            if (Rel.SymIndex < Out.Symbols.size()) Rel.SymName = Out.Symbols[Rel.SymIndex].Name;
            Out.Relocations.push_back(std::move(Rel));
        }
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Core::Rpx
