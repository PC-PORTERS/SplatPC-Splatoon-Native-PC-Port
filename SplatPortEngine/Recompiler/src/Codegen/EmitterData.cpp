#include "Codegen/CppEmitter.hpp"
#include <cstdio>
#include <iomanip>
#include <utility>
#include <vector>

namespace SplatPortEngine::Recompiler::Codegen {

void CppEmitter::EmitData(std::ostream& Out) {
    std::vector<std::pair<std::string, uint32_t>> Sections;

    for (const auto& Ds : Ir.DataSections) {
        if (Ds.Data.empty() || Ds.Name.empty() || Ds.Name[0] == '\0') continue;
        // Skip OS import sections at 0x80000000+; handled by the host runtime.
        if (Ds.GuestAddr >= 0x80000000u) continue;

        bool Printable = true;
        for (unsigned char C : Ds.Name) {
            if (C < 0x20 || C > 0x7E) {
                Printable = false;
                break;
            }
        }
        std::string DisplayName = Ds.Name;
        if (!Printable) {
            char Buf[24];
            std::snprintf(Buf, sizeof(Buf), "section@0x%08X", Ds.GuestAddr);
            DisplayName = Buf;
        }

        const std::string DName = Names.DataName(Ds.GuestAddr, Ds.Name);
        Out << "// " << DisplayName << " @ 0x" << std::hex << Ds.GuestAddr << "\n"
            << (Ds.ReadOnly ? "static const uint8_t " : "static uint8_t ") << DName << "[0x" << std::hex
            << Ds.Data.size() << "] = {\n    ";
        for (size_t I = 0; I < Ds.Data.size(); ++I) {
            Out << "0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(Ds.Data[I]);
            if (I + 1 < Ds.Data.size()) Out << ((I + 1) % 16 == 0 ? ",\n    " : ", ");
        }
        Out << "\n};\n\n";
        Sections.emplace_back(DName, Ds.GuestAddr);
    }

    if (Config.EmitC) {
        Out << "#include <string.h>\n"
            << "void " << Ir.Name << "_data_init(uint8_t* Arena) {\n";
        for (const auto& [DName, Addr] : Sections) {
            Out << "    memcpy(Arena + 0x" << std::hex << Addr << "u, " << DName << ", sizeof(" << DName << "));\n";
        }
    } else {
        Out << "#include <cstring>\n"
            << "extern \"C\" void " << Ir.Name << "_data_init(uint8_t* Arena) {\n";
        for (const auto& [DName, Addr] : Sections) {
            Out << "    std::memcpy(Arena + 0x" << std::hex << Addr << "u, " << DName << ", sizeof(" << DName
                << "));\n";
        }
    }
    Out << "}\n";
}

} // namespace SplatPortEngine::Recompiler::Codegen
