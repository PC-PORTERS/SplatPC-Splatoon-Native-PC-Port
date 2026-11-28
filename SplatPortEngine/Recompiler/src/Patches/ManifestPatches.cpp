#include "Patches/ManifestPatches.hpp"
#include "Ppc/Assembler.hpp"
#include "Utils.hpp"
#include <map>

namespace SplatPortEngine::Recompiler::Patches {
namespace Detail {

struct PatchTarget {
    std::size_t Section{};
    std::size_t Offset{};
};

static bool ResolveTargets(const Core::Rpx::RpxModule& Image, const std::vector<EncodedPatch>& Encoded,
                           std::vector<PatchTarget>& OutTargets, std::vector<std::string>& OutErrors) {
    OutTargets.clear();
    OutTargets.reserve(Encoded.size());

    for (const EncodedPatch& Patch : Encoded) {
        const std::string Where = Utils::FormatHex32(Patch.Address);
        bool Found = false;
        for (std::size_t I = 0; I < Image.Sections.size(); ++I) {
            const auto& Sec = Image.Sections[I];
            if (!Sec.IsAllocated() || !Sec.IsExecutable()) continue;
            if (Patch.Address < Sec.Address) continue;
            if (uint64_t(Patch.Address) + 4u > uint64_t(Sec.Address) + Sec.Data.size()) continue;
            OutTargets.push_back({I, static_cast<std::size_t>(Patch.Address - Sec.Address)});
            Found = true;
            break;
        }
        if (!Found) OutErrors.push_back("[patches] " + Where + ": not in an executable section");
    }
    return OutErrors.empty();
}

} // namespace Detail

bool Encode(const Manifest::ManifestDocument& Doc, std::vector<EncodedPatch>& OutEncoded,
            std::vector<std::string>& OutErrors) {
    OutEncoded.clear();
    OutEncoded.reserve(Doc.Patches.size());
    std::map<uint32_t, std::string> Seen;

    for (const auto& Patch : Doc.Patches) {
        const std::string Where = Utils::FormatHex32(Patch.Address);
        const auto [It, Inserted] = Seen.emplace(Patch.Address, Patch.Instruction);
        if (!Inserted) {
            OutErrors.push_back("[patches] " + Where + ": duplicate address");
            continue;
        }

        uint32_t Word = 0;
        std::string Error;
        if (!Ppc::Assemble(Patch.Instruction, Patch.Address, Word, &Error)) {
            OutErrors.push_back("[patches] " + Where + ": " + Error);
            continue;
        }
        OutEncoded.push_back({Patch.Address, Word, Patch.Instruction});
    }
    return OutErrors.empty();
}

bool Validate(const Manifest::ManifestDocument& Doc, const Core::Rpx::RpxModule& Image,
              std::vector<std::string>& OutErrors) {
    std::vector<EncodedPatch> Encoded;
    if (!Encode(Doc, Encoded, OutErrors)) return false;
    std::vector<Detail::PatchTarget> Targets;
    return Detail::ResolveTargets(Image, Encoded, Targets, OutErrors);
}

bool Apply(const Manifest::ManifestDocument& Doc, Core::Rpx::RpxModule& Image, std::vector<std::string>& OutErrors) {
    std::vector<EncodedPatch> Encoded;
    if (!Encode(Doc, Encoded, OutErrors)) return false;

    std::vector<Detail::PatchTarget> Targets;
    if (!Detail::ResolveTargets(Image, Encoded, Targets, OutErrors)) return false;

    for (std::size_t I = 0; I < Encoded.size(); ++I) {
        const uint32_t Word = Encoded[I].Word;
        std::vector<uint8_t>& Data = Image.Sections[Targets[I].Section].Data;
        const std::size_t Offset = Targets[I].Offset;
        Data[Offset] = static_cast<uint8_t>(Word >> 24);
        Data[Offset + 1] = static_cast<uint8_t>(Word >> 16);
        Data[Offset + 2] = static_cast<uint8_t>(Word >> 8);
        Data[Offset + 3] = static_cast<uint8_t>(Word);
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Patches
