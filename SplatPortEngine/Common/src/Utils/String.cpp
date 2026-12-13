#include "Utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace SplatPortEngine::Utils {

std::string Trim(std::string_view Text) {
    size_t Begin = 0;
    while (Begin < Text.size() && std::isspace(static_cast<unsigned char>(Text[Begin]))) ++Begin;
    size_t End = Text.size();
    while (End > Begin && std::isspace(static_cast<unsigned char>(Text[End - 1]))) --End;
    return std::string(Text.substr(Begin, End - Begin));
}

void TrimTrailingNewlines(std::string& Text) {
    while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r')) Text.pop_back();
}

std::string ToLower(std::string_view Text) {
    std::string Out;
    Out.reserve(Text.size());
    for (unsigned char Ch : Text) Out.push_back(static_cast<char>(std::tolower(Ch)));
    return Out;
}

std::string ToUpper(std::string_view Text) {
    std::string Out;
    Out.reserve(Text.size());
    for (unsigned char Ch : Text) Out.push_back(static_cast<char>(std::toupper(Ch)));
    return Out;
}

std::string ToPascalCase(std::string_view Snake) {
    std::string Out;
    bool UpperNext = true;
    for (unsigned char Ch : Snake) {
        if (Ch == '_' || Ch == '-') {
            UpperNext = true;
            continue;
        }
        Out.push_back(static_cast<char>(UpperNext ? std::toupper(Ch) : std::tolower(Ch)));
        UpperNext = false;
    }
    return Out;
}

std::string SanitizeIdentifier(std::string_view Name) {
    std::string Out;
    Out.reserve(Name.size());
    for (unsigned char Ch : Name) {
        if (std::isalnum(Ch) || Ch == '_')
            Out.push_back(static_cast<char>(Ch));
        else
            Out.push_back('_');
    }
    if (!Out.empty() && std::isdigit(static_cast<unsigned char>(Out[0]))) Out = "_" + Out;
    return Out;
}

std::string StripComment(std::string_view Line) {
    for (size_t Index = 0; Index < Line.size(); ++Index) {
        if (Line[Index] == '#') return std::string(Line.substr(0, Index));
        if (Line[Index] == '/' && Index + 1 < Line.size() && Line[Index + 1] == '/') {
            return std::string(Line.substr(0, Index));
        }
    }
    return std::string(Line);
}

bool IsHex(std::string_view Text) {
    if (Text.empty()) return false;
    for (const char C : Text) {
        const bool Digit = C >= '0' && '9' >= C;
        const bool Lower = C >= 'a' && 'f' >= C;
        const bool Upper = C >= 'A' && 'F' >= C;
        if (!Digit && !Lower && !Upper) return false;
    }
    return true;
}

bool IsHex(std::string_view Text, size_t Len) {
    return Text.size() == Len && IsHex(Text);
}

std::string CleanOneLine(std::string_view Text) {
    std::string Out(Text);
    for (size_t I = 0; Out.size() > I; ++I) {
        if (Out[I] == '|' || Out[I] == '\n' || Out[I] == '\r') Out[I] = ' ';
    }
    return Out;
}

std::string FormatHex32(uint32_t Value) {
    char Buffer[16];
    std::snprintf(Buffer, sizeof(Buffer), "0x%08X", Value);
    return std::string(Buffer);
}

std::string FormatHex64(uint64_t Value) {
    char Buffer[24];
    std::snprintf(Buffer, sizeof(Buffer), "0x%016llX", static_cast<unsigned long long>(Value));
    return std::string(Buffer);
}

std::string ToHex(std::span<const uint8_t> Bytes) {
    static constexpr char Digits[] = "0123456789abcdef";
    std::string Out;
    Out.reserve(Bytes.size() * 2u);
    for (uint8_t Byte : Bytes) {
        Out.push_back(Digits[Byte >> 4]);
        Out.push_back(Digits[Byte & 0x0Fu]);
    }
    return Out;
}

bool ParseHex(std::string_view Text, uint32_t& Out) {
    const auto Parsed = ParseHexU64(Text);
    if (!Parsed || *Parsed > UINT32_MAX) return false;
    Out = static_cast<uint32_t>(*Parsed);
    return true;
}

bool ParseHex(std::string_view Text, uint64_t& Out) {
    const auto Parsed = ParseHexU64(Text);
    if (!Parsed) return false;
    Out = *Parsed;
    return true;
}

std::optional<uint64_t> ParseHexU64(std::string_view Text) {
    std::string Trimmed = Trim(Text);
    if (Trimmed.empty()) return std::nullopt;
    while (!Trimmed.empty() && (Trimmed.back() == 'u' || Trimmed.back() == 'U')) Trimmed.pop_back();
    if (Trimmed.size() >= 2 && Trimmed[0] == '0' && (Trimmed[1] == 'x' || Trimmed[1] == 'X')) {
        Trimmed.erase(0, 2);
    }
    if (Trimmed.empty()) return std::nullopt;
    uint64_t Value = 0;
    for (unsigned char Ch : Trimmed) {
        uint64_t Digit = 0;
        if (Ch >= '0' && Ch <= '9')
            Digit = Ch - '0';
        else if (Ch >= 'a' && Ch <= 'f')
            Digit = 10 + (Ch - 'a');
        else if (Ch >= 'A' && Ch <= 'F')
            Digit = 10 + (Ch - 'A');
        else
            return std::nullopt;
        if (Value > (UINT64_MAX >> 4)) return std::nullopt;
        Value = (Value << 4) | Digit;
    }
    return Value;
}

std::vector<std::string> SplitWhitespace(std::string_view Text) {
    std::vector<std::string> Tokens;
    size_t Pos = 0;
    while (Pos < Text.size()) {
        while (Pos < Text.size() && std::isspace(static_cast<unsigned char>(Text[Pos]))) ++Pos;
        if (Pos >= Text.size()) break;
        const size_t Start = Pos;
        while (Pos < Text.size() && !std::isspace(static_cast<unsigned char>(Text[Pos]))) ++Pos;
        Tokens.emplace_back(Text.substr(Start, Pos - Start));
    }
    return Tokens;
}

void CopyToBuffer(char* Dst, size_t Capacity, std::string_view Src) {
    if (!Dst || Capacity == 0u) return;
    const size_t Count = std::min(Src.size(), Capacity - 1u);
    if (Count > 0u) std::memcpy(Dst, Src.data(), Count);
    Dst[Count] = '\0';
}

} // namespace SplatPortEngine::Utils
