#include "Cafe/NnAct.hpp"
#include "Core/Paths.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Utils/Binary.hpp"

#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>

namespace SplatPortEngine::Runtime::Cafe {

static std::u16string ResolveOfflineMiiName() {
    const char* EnvPlayer = std::getenv("SPLATPORT_PLAYER_NAME");
    if (!EnvPlayer || !*EnvPlayer) EnvPlayer = std::getenv("SPLATPORT_MII_NAME");

    std::string Candidate;
    if (EnvPlayer && *EnvPlayer) {
        Candidate = EnvPlayer;
    } else {
        std::ifstream In(ResolveSettingsPath());
        for (std::string Line; In && std::getline(In, Line);) {
            if (Line.rfind("player_name=", 0) == 0) {
                Candidate = Line.substr(12);
                while (!Candidate.empty() &&
                       (Candidate.back() == '\r' || Candidate.back() == ' ' || Candidate.back() == '\t')) {
                    Candidate.pop_back();
                }
                break;
            }
        }
    }

    if (!Candidate.empty()) {
        std::u16string Name;
        for (char Ch : Candidate) {
            if (Name.size() >= ActMiiNameMax) break;
            Name.push_back(static_cast<char16_t>(static_cast<unsigned char>(Ch)));
        }
        if (!Name.empty()) return Name;
    }

    return u"default";
}

std::u16string ActActiveMiiName() {
    const std::string Pseudo = Online::GetOnlineConfig().Online ? Online::GetPseudo() : std::string();
    if (Pseudo.empty()) return ResolveOfflineMiiName();
    return Online::ToMiiName(Pseudo, u"default");
}

uint16_t FflCrc16(const uint8_t* Data, size_t Length) {
    return Utils::Crc16Ccitt({Data, Length});
}

FflStoreData ActDefaultMii(std::u16string_view Name) {
    if (Name.empty() || Name.size() > ActMiiNameMax) {
        throw std::invalid_argument("Mii name must be 1..10 UTF-16 units");
    }

    // Halfwords are stored little-endian after byte-swapping the authored big-endian words.
    FflStoreData Mii{};
    auto PutLe16 = [&](size_t Offset, uint16_t Value) {
        Mii[Offset] = static_cast<uint8_t>(Value);
        Mii[Offset + 1] = static_cast<uint8_t>(Value >> 8);
    };
    for (size_t Offset = 0; Offset < Mii.size(); Offset += 2) PutLe16(Offset, 1u);
    PutLe16(0x02u, 1u | (1u << 12));
    PutLe16(0x3Au, 1u | (3u << 9));

    // Big-endian 0x00033334 halfword-swapped at +0x08..+0x0B.
    Mii[0x08] = 0x03u;
    Mii[0x09] = 0x00u;
    Mii[0x0A] = 0x34u;
    Mii[0x0B] = 0x33u;

    for (size_t I = 0; I < ActMiiNameMax; ++I) {
        PutLe16(0x1Au + I * 2u, I < Name.size() ? static_cast<uint16_t>(Name[I]) : 0u);
    }

    for (uint32_t Counter = 0;; ++Counter) {
        Mii[4] = static_cast<uint8_t>(Counter >> 24);
        Mii[5] = static_cast<uint8_t>(Counter >> 16);
        Mii[6] = static_cast<uint8_t>(Counter >> 8);
        Mii[7] = static_cast<uint8_t>(Counter);
        if (FflCrc16(Mii.data(), Mii.size()) == 0u) return Mii;
        if (Counter == UINT32_MAX) throw std::runtime_error("No CRC-valid default Mii exists");
    }
}

} // namespace SplatPortEngine::Runtime::Cafe
