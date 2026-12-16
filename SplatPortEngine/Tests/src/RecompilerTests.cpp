#include "Manifest/ManifestParser.hpp"
#include "Ppc/Assembler.hpp"
#include "Ppc/Decoder.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

namespace SplatPortEngine::Tests {

TEST_CASE("PPC assembler and decoder round-trip", "[recompiler][ppc]") {
    using namespace Recompiler::Ppc;
    struct Case {
        const char* Text;
        uint32_t Pc;
        Mnemonic ExpectedMnemonic;
    };
    constexpr Case Cases[] = {
        {"nop", 0x02000100u, Mnemonic::Nop},
        {"addi r3, r4, 16", 0x02000104u, Mnemonic::AddI},
        {"blr", 0x02000108u, Mnemonic::Blr},
        {"b 0x02000200", 0x0200010Cu, Mnemonic::B},
    };
    for (const auto& C : Cases) {
        uint32_t Word = 0u;
        std::string Err;
        INFO("Asm: " << C.Text);
        REQUIRE(Assemble(C.Text, C.Pc, Word, &Err));
        const auto Insn = Decode(Word, C.Pc);
        REQUIRE(Insn.has_value());
        REQUIRE(Insn->MnemonicKind == C.ExpectedMnemonic);
        REQUIRE_FALSE(Disassemble(*Insn).empty());
    }
}

TEST_CASE("Manifest text parser extracts sections and globals", "[recompiler][manifest]") {
    const std::string Sample = R"(
[manifest]
format = splatport-manifest/1
id = test-rev

[identity]
entry_point = 0x02D37254
sda_base = 0x10277580
sda2_base = 0x10008000

[modules]
gx2 = Addresses/Gx2Addrs.hpp

[globals]
RenderManager = 0x101E7BDC

[imports]
gx2!GX2DrawDone = 0x02DD0E98
)";
    const auto Doc = Recompiler::Manifest::ParseText(Sample, "memory://test.manifest");
    REQUIRE(Doc.Errors.empty());
    REQUIRE(Doc.IdentityU32("entry_point") == 0x02D37254u);
    REQUIRE(Doc.IdentityU32("sda_base") == 0x10277580u);
    REQUIRE(Doc.Globals.at("RenderManager") == 0x101E7BDCu);
    REQUIRE(Doc.Imports.size() == 1u);
    REQUIRE(Doc.Imports[0].Address == 0x02DD0E98u);
    REQUIRE(Doc.Imports[0].Module == "gx2");
    REQUIRE(Doc.Imports[0].Symbol == "GX2DrawDone");
}

} // namespace SplatPortEngine::Tests
