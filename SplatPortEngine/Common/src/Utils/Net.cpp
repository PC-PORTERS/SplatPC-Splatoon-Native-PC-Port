#include "Utils.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>

namespace SplatPortEngine::Utils {

bool IsValidIpv4(std::string_view Address) {
    if (Address.empty() || Address.size() > 15u) return false;
    size_t Pos = 0u;
    for (unsigned Part = 0u; Part < 4u; ++Part) {
        const size_t Dot = (Part < 3u) ? Address.find('.', Pos) : Address.size();
        if (Dot == std::string_view::npos || Dot <= Pos || Dot - Pos > 3u) return false;
        unsigned Octet = 0u;
        for (size_t I = Pos; I < Dot; ++I) {
            const unsigned char Ch = static_cast<unsigned char>(Address[I]);
            if (!std::isdigit(Ch)) return false;
            Octet = Octet * 10u + unsigned(Ch - '0');
        }
        if (Octet > 255u) return false;
        Pos = Dot + 1u;
    }
    return Pos == Address.size() + 1u;
}

bool IsValidUrl(std::string_view Url) {
    bool IsLoopbackOnly = false;
    std::string_view Rest;
    if (Url.starts_with("https://")) {
        Rest = Url.substr(8u);
    } else if (Url.starts_with("http://")) {
        Rest = Url.substr(7u);
        IsLoopbackOnly = true;
    } else {
        return false;
    }

    const size_t Slash = Rest.find('/');
    const std::string_view Authority = (Slash == std::string_view::npos) ? Rest : Rest.substr(0u, Slash);
    const std::string_view Path = (Slash == std::string_view::npos) ? std::string_view{} : Rest.substr(Slash);
    if (Authority.empty()) return false;
    for (unsigned char Ch : Path) {
        if (std::isspace(Ch)) return false;
    }

    const size_t Colon = Authority.rfind(':');
    const std::string_view Host = (Colon == std::string_view::npos) ? Authority : Authority.substr(0u, Colon);
    if (Host.empty()) return false;
    if (Colon != std::string_view::npos) {
        const std::string_view PortStr = Authority.substr(Colon + 1u);
        if (PortStr.empty() || PortStr.size() > 5u) return false;
        for (unsigned char Ch : PortStr) {
            if (!std::isdigit(Ch)) return false;
        }
        unsigned Port = 0u;
        const auto R = std::from_chars(PortStr.data(), PortStr.data() + PortStr.size(), Port);
        if (R.ec != std::errc{} || Port > 65535u) return false;
    }

    if (IsLoopbackOnly) return Host == "127.0.0.1" || Host == "localhost";
    for (unsigned char Ch : Host) {
        if (!std::isalnum(Ch) && Ch != '.' && Ch != '-') return false;
    }
    return true;
}

std::u16string ToMiiName(std::string_view Utf8, std::u16string_view Fallback) {
    std::u16string Out;
    for (size_t I = 0; I < Utf8.size() && Out.size() < 10u;) {
        const uint8_t First = static_cast<uint8_t>(Utf8[I]);
        uint32_t Cp = 0;
        size_t N = 0;
        if (First < 0x80) {
            Cp = First;
            N = 1;
        } else if (First >= 0xC2 && First <= 0xDF) {
            Cp = First & 31u;
            N = 2;
        } else if (First >= 0xE0 && First <= 0xEF) {
            Cp = First & 15u;
            N = 3;
        } else if (First >= 0xF0 && First <= 0xF4) {
            Cp = First & 7u;
            N = 4;
        } else {
            ++I;
            continue;
        }
        bool Good = I + N <= Utf8.size();
        for (size_t K = 1; Good && K < N; ++K) {
            const uint8_t C = static_cast<uint8_t>(Utf8[I + K]);
            Good = (C & 0xC0u) == 0x80u;
            Cp = (Cp << 6) | (C & 63u);
        }
        if (!Good) {
            ++I;
            continue;
        }
        I += N;
        if ((N == 2 && Cp < 0x80) || (N == 3 && Cp < 0x800) || (N == 4 && Cp < 0x10000)) continue;
        const bool Invisible = (Cp >= 0x200B && Cp <= 0x200F) || (Cp >= 0x2028 && Cp <= 0x202E) ||
                               (Cp >= 0x2066 && Cp <= 0x2069) || Cp == 0xFEFF;
        if (Cp >= 0x20 && !(Cp >= 0x7F && Cp < 0xA0) && Cp <= 0xFFFF && !(Cp >= 0xD800 && Cp <= 0xDFFF) && !Invisible) {
            Out += static_cast<char16_t>(Cp);
        }
    }
    while (!Out.empty() && Out.back() == u' ') Out.pop_back();
    if (Out.empty()) {
        for (char16_t C : Fallback) {
            if (Out.size() < 10u && C >= 0x20 && C != 0x7F && !(C >= 0xD800 && C <= 0xDFFF)) Out += C;
        }
        while (!Out.empty() && Out.back() == u' ') Out.pop_back();
    }
    return Out;
}

void FillNexToken(uint8_t* Out, std::string_view Token, std::string_view Password, std::string_view Host,
                  uint16_t Port) {
    std::memset(Out, 0, NexTokenSize);
    std::memcpy(Out + 0x000u, Token.data(), std::min<size_t>(Token.size(), 0x200u));
    std::memcpy(Out + 0x204u, Password.data(), std::min<size_t>(Password.size(), 0x40u));
    std::memcpy(Out + 0x248u, Host.data(), std::min<size_t>(Host.size(), 0x0Fu));
    Out[0x258u] = static_cast<uint8_t>(Port >> 8);
    Out[0x259u] = static_cast<uint8_t>(Port);
}

} // namespace SplatPortEngine::Utils
