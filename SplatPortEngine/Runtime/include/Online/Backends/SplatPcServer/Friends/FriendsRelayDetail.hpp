#pragma once

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends::RelayDetail {

inline const std::string& ZeroMode() {
    static const std::string Z(88, '0');
    return Z;
}
inline const std::regex& PidRegex() {
    static const std::regex R("[0-9a-f]{8}");
    return R;
}
inline const std::regex& ModeRegex() {
    static const std::regex R("[0-9a-f]{88}");
    return R;
}
inline const std::regex& PseudoRegex() {
    static const std::regex R("[A-Za-z0-9 _.\\-]{2,10}");
    return R;
}

inline std::string Strip(const std::string& S) {
    const size_t B = S.find_first_not_of(" \t\r\n\v\f");
    const size_t E = S.find_last_not_of(" \t\r\n\v\f");
    return B == std::string::npos ? std::string() : S.substr(B, E - B + 1);
}

inline std::string Lower(std::string S) {
    for (char& C : S) {
        if (C >= 'A' && C <= 'Z') C = char(C - 'A' + 'a');
    }
    return S;
}

inline std::string OneLine(std::string S) {
    for (char& C : S) {
        if (static_cast<unsigned char>(C) < 0x20 || C == '|') C = ' ';
    }
    return S;
}

inline std::string ReadText(const std::filesystem::path& Path) {
    std::ifstream In(Path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
}

inline std::map<std::string, std::string> ReadKv(const std::filesystem::path& Path) {
    std::map<std::string, std::string> Values;
    const std::string Text = ReadText(Path);
    size_t Start = 0;
    while (Start < Text.size()) {
        size_t End = Text.find('\n', Start);
        if (End == std::string::npos) End = Text.size();
        std::string Line = Text.substr(Start, End - Start);
        if (!Line.empty() && Line.back() == '\r') Line.pop_back();
        const size_t Eq = Line.find('=');
        if (Eq != std::string::npos) Values[Lower(Strip(Line.substr(0, Eq)))] = Strip(Line.substr(Eq + 1));
        Start = End + 1;
    }
    return Values;
}

inline void WriteAtomic(const std::filesystem::path& Path, const std::string& Text) {
    auto Tmp = Path;
#if defined(_WIN32)
    Tmp += "." + std::to_string(_getpid()) + ".tmp";
#else
    Tmp += "." + std::to_string(int(getpid())) + ".tmp";
#endif
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        Out << Text;
    }
    std::error_code Ec;
    std::filesystem::rename(Tmp, Path, Ec);
    if (Ec) std::filesystem::remove(Tmp, Ec);
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Friends::RelayDetail
