#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"

#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {

static constexpr uint16_t NfpReleaseYear = 2015u;
static constexpr uint8_t NfpReleaseMonth = 5u;
static constexpr uint8_t NfpReleaseDay = 29u;
static constexpr uint16_t NfpApplicationAreaSize = 0xD8u;
static constexpr uint8_t NfpTagTypeType2 = 1u << 1;

static void PutBe16(uint8_t* Out, uint16_t Value) {
    Out[0] = static_cast<uint8_t>(Value >> 8);
    Out[1] = static_cast<uint8_t>(Value);
}

static void PutDate(uint8_t* Out) {
    PutBe16(Out, NfpReleaseYear);
    Out[2] = NfpReleaseMonth;
    Out[3] = NfpReleaseDay;
}

bool NfpParseDump(std::span<const uint8_t> Data, std::u16string_view Nickname, NfpTag& Tag, std::string& Error) {
    auto Matches = [&](size_t Offset, std::initializer_list<uint8_t> Bytes) {
        return std::equal(Bytes.begin(), Bytes.end(), Data.begin() + Offset);
    };

    if (Data.size() < NfpDumpMinSize) {
        Error = "not an amiibo dump (an NTAG215 .bin is 540 bytes)";
        return false;
    }

    if (!Matches(0x0Cu, {0xF1, 0x10, 0xFF, 0xEE}) || !Matches(0x0Au, {0x0F, 0xE0}) ||
        !Matches(0x20Cu, {0x00, 0x00, 0x00, 0x04}) || !Matches(0x210u, {0x5F, 0x00, 0x00, 0x00})) {
        Error = "not an NTAG215 amiibo dump (invalid lock or config pages)";
        return false;
    }

    if (Nickname.empty() || Nickname.size() > NfpNicknameMax) {
        Error = "nickname must be 1..10 characters";
        return false;
    }

    // Byte 3 is the BCC0 check byte, omitted from the 7-byte UID.
    Tag.Uid = {Data[0], Data[1], Data[2], Data[4], Data[5], Data[6], Data[7]};
    std::copy_n(Data.begin() + 0x54, Tag.Id.size(), Tag.Id.begin());
    Tag.WriteCounter = {Data[0x11], Data[0x12]};
    Tag.Nickname = Nickname;
    return true;
}

bool NfpLoadDump(const std::filesystem::path& Path, NfpTag& Tag, std::string& Error) {
    std::ifstream File(Path, std::ios::binary);
    if (!File) {
        Error = "cannot open the file";
        return false;
    }

    std::vector<uint8_t> Data(1024u);
    File.read(reinterpret_cast<char*>(Data.data()), static_cast<std::streamsize>(Data.size()));
    Data.resize(static_cast<size_t>(File.gcount()));

    std::u16string Nickname;
    for (char16_t Ch : Path.stem().u16string()) {
        if (Nickname.size() < NfpNicknameMax) Nickname.push_back(Ch);
    }
    if (Nickname.empty()) Nickname = u"amiibo";

    return NfpParseDump(Data, Nickname, Tag, Error);
}

std::array<uint8_t, NfpTagInfoSize> NfpTagInfo(const NfpTag& Tag) {
    std::array<uint8_t, NfpTagInfoSize> Out{};
    Out[0] = static_cast<uint8_t>(Tag.Uid.size());
    std::copy(Tag.Uid.begin(), Tag.Uid.end(), Out.begin() + 1);
    Out[0x21] = NfpTagTypeType2;
    return Out;
}

std::array<uint8_t, NfpCommonInfoSize> NfpCommonInfo(const NfpTag& Tag) {
    std::array<uint8_t, NfpCommonInfoSize> Out{};
    PutDate(&Out[0x00]);
    Out[0x04] = Tag.WriteCounter[0];
    Out[0x05] = Tag.WriteCounter[1];
    Out[0x06] = Tag.Id[0];
    Out[0x07] = Tag.Id[1];
    Out[0x08] = Tag.Id[2];
    Out[0x09] = Tag.Id[6];
    Out[0x0A] = Tag.Id[4];
    Out[0x0B] = Tag.Id[5];
    Out[0x0C] = Tag.Id[3];
    PutBe16(&Out[0x0E], NfpApplicationAreaSize);
    return Out;
}

std::array<uint8_t, NfpRegisterInfoSize> NfpRegisterInfo(const NfpTag& Tag) {
    std::array<uint8_t, NfpRegisterInfoSize> Out{};
    // Build the owner Mii once to avoid repeating the CRC search mid-scan.
    static const FflStoreData OwnerMii = ActDefaultMii(u"default");
    std::copy(OwnerMii.begin(), OwnerMii.end(), Out.begin());

    const std::u16string_view Name(Tag.Nickname);
    if (Name.empty() || Name.size() > NfpNicknameMax) {
        throw std::invalid_argument("amiibo nickname must be 1..10 units");
    }
    for (size_t I = 0; I < Name.size(); ++I) PutBe16(&Out[0x60 + I * 2u], static_cast<uint16_t>(Name[I]));
    PutDate(&Out[0x78]);
    return Out;
}

uint32_t NfpErrorCode(uint32_t Result) {
    const uint32_t Level = (Result >> 27) & 3u;
    uint32_t Mask = Level == 3u ? 0x7F00000u : 0x1FF00000u;
    if ((Result & Mask) == 0x1B00000u && (Result & 0x80000000u)) {
        Mask = Level == 3u ? 0x3FFu : 0xFFFFFu;
        return ((Result & Mask) >> 7) + 1680000u;
    }
    return 1680000u;
}

} // namespace SplatPortEngine::Runtime::Cafe
