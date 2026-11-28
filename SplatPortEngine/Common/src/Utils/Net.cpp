#include "Utils.hpp"

#include <cctype>
#include <charconv>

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

} // namespace SplatPortEngine::Utils
