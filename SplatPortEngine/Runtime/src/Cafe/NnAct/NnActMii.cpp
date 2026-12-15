#include "Cafe/NnAct.hpp"
#include "Core/Paths.hpp"
#include "Online/OnlineManager.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <fstream>
#include <stdexcept>
#include <string>

namespace SplatPortEngine::Runtime::Cafe {

static std::u16string ResolveOfflineMiiName() {
    const std::string EnvPlayer = Utils::GetEnv({"SPLATPORT_PLAYER_NAME", "SPLATPORT_MII_NAME"});

    std::string Candidate;
    if (!EnvPlayer.empty()) {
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
    const std::string Name = Online::OnlineManager::ActiveBackend().GetMiiNameUtf8();
    if (Name.empty()) return ResolveOfflineMiiName();
    return Utils::ToMiiName(Name, u"default");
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
    for (size_t Offset = 0; Offset < Mii.size(); Offset += 2) Utils::WriteLe16(Mii.data() + Offset, 1u);
    Utils::WriteLe16(Mii.data() + 0x02u, 1u | (1u << 12));
    Utils::WriteLe16(Mii.data() + 0x3Au, 1u | (3u << 9));

    // Big-endian 0x00033334 halfword-swapped at +0x08..+0x0B.
    Mii[0x08] = 0x03u;
    Mii[0x09] = 0x00u;
    Mii[0x0A] = 0x34u;
    Mii[0x0B] = 0x33u;

    for (size_t I = 0; I < ActMiiNameMax; ++I) {
        Utils::WriteLe16(Mii.data() + 0x1Au + I * 2u, I < Name.size() ? static_cast<uint16_t>(Name[I]) : 0u);
    }

    for (uint32_t Counter = 0;; ++Counter) {
        Utils::WriteBe32(Mii.data() + 4u, Counter);
        if (FflCrc16(Mii.data(), Mii.size()) == 0u) return Mii;
        if (Counter == UINT32_MAX) throw std::runtime_error("No CRC-valid default Mii exists");
    }
}

} // namespace SplatPortEngine::Runtime::Cafe
