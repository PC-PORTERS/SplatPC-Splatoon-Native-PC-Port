#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Utils {

enum class LogLevel : int { Debug = 0, Info, Warning, Error, Fatal, Off };

class Logger {
public:
    static void SetLevel(LogLevel Level);
    static LogLevel GetLevel();
    static void SetColorEnabled(bool Enabled);
    static bool IsColorEnabled();
    static void SetLogFile(std::string_view Path);
    static std::string GetLogFile();

#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    static void
    TraceLog(LogLevel Level, const char* Tag, const char* Format, ...);
    static void TraceLogArgs(LogLevel Level, const char* Tag, const char* Format, std::va_list Args);
    static void WriteLine(LogLevel Level, const char* Tag, std::string_view Message);
};

class LogLine {
public:
    LogLine(LogLevel Level, const char* Tag) : LevelValue(Level), TagValue(Tag) {}
    ~LogLine() {
        const std::string Text = Stream.str();
        if (!Text.empty()) Logger::WriteLine(LevelValue, TagValue, Text);
    }
    LogLine(const LogLine&) = delete;
    LogLine& operator=(const LogLine&) = delete;

    template <typename T> LogLine& operator<<(const T& Value) {
        Stream << Value;
        return *this;
    }

private:
    LogLevel LevelValue;
    const char* TagValue;
    std::ostringstream Stream;
};

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
inline void
TraceLog(LogLevel Level, const char* Tag, const char* Format, ...) {
    std::va_list Args;
    va_start(Args, Format);
    Logger::TraceLogArgs(Level, Tag, Format, Args);
    va_end(Args);
}

inline LogLine TraceStream(LogLevel Level, const char* Tag) {
    return LogLine(Level, Tag);
}

// Hashing utilities (FNV-1a 64, SHA-256 and a multi-lane 64-bit block hash).
uint64_t Fnv1a64(std::string_view Data);
uint64_t Fnv1a64Bytes(const uint8_t* Data, size_t Size);
// Hashes an arbitrary memory block in 32/8/1-byte lanes; used for content and key hashing.
uint64_t HashBytes(const void* Data, size_t Bytes);

// Legacy PRUDP wire crypto (MD5, HMAC-MD5, RC4) and secure random bytes.
void Md5Digest(const uint8_t* Data, size_t Size, uint8_t Out[16]);
void HmacMd5(const uint8_t* Key, size_t KeySize, const uint8_t* Data, size_t Size, uint8_t Out[16]);
void FillRandomBytes(uint8_t* Out, size_t Size);
class Rc4Cipher {
public:
    Rc4Cipher(const uint8_t* Key, size_t KeySize);
    void Transform(uint8_t* Data, size_t Size);

private:
    uint8_t State[256]{};
    uint8_t IndexI{0};
    uint8_t IndexJ{0};
};
std::string Sha256Hex(const uint8_t* Data, size_t Size);
std::string FileSha256Hex(const std::string& Path, std::string* OutError = nullptr);

// String utilities.
std::string Trim(std::string_view Text);
void TrimTrailingNewlines(std::string& Text);
std::string ToLower(std::string_view Text);
std::string ToUpper(std::string_view Text);
std::string ToPascalCase(std::string_view Snake);
std::string SanitizeIdentifier(std::string_view Name);
std::string StripComment(std::string_view Line);
std::string FormatHex32(uint32_t Value);
std::string FormatHex64(uint64_t Value);
std::string ToHex(std::span<const uint8_t> Bytes);
bool IsHex(std::string_view Text);
bool IsHex(std::string_view Text, size_t Len);
std::string CleanOneLine(std::string_view Text);
bool ParseHex(std::string_view Text, uint32_t& Out);
bool ParseHex(std::string_view Text, uint64_t& Out);
std::optional<uint64_t> ParseHexU64(std::string_view Text);
std::vector<std::string> SplitWhitespace(std::string_view Text);
void CopyToBuffer(char* Dst, size_t Capacity, std::string_view Src);

// File & environment utilities.
std::optional<std::string> ReadTextFile(const std::string& Path, std::string* OutError = nullptr);
std::optional<std::vector<uint8_t>> ReadBinaryFile(const std::string& Path, std::string* OutError = nullptr);
bool WriteTextFile(const std::string& Path, std::string_view Content, std::string* OutError = nullptr);
bool WriteFileIfChanged(const std::string& Path, std::string_view Content, std::string* OutError = nullptr);
bool ReadFileBytes(const std::filesystem::path& Path, std::vector<uint8_t>& Out);
bool WriteFileAtomic(const std::filesystem::path& Path, const void* Data, size_t Size);
bool WriteFileAtomic(const std::filesystem::path& Path, std::string_view Content);
bool WriteFileAtomic(const std::filesystem::path& Path, const std::filesystem::path& Tmp, const void* Data,
                     size_t Size);
bool WriteFileAtomic(const std::filesystem::path& Path, const std::filesystem::path& Tmp, std::string_view Content);

// Environment utilities: IsEnv reports a variable set to a non-empty value, GetEnv returns that value.
inline bool IsEnv(const char* Name) {
    if (!Name || !*Name) return false;
    const char* Value = std::getenv(Name);
    return Value && *Value;
}

inline bool IsEnv(std::initializer_list<const char*> Names) {
    for (const char* Name : Names) {
        if (IsEnv(Name)) return true;
    }
    return false;
}

inline std::string GetEnv(const char* Name, std::string_view Fallback = {}) {
    if (!Name || !*Name) return std::string(Fallback);
    const char* Value = std::getenv(Name);
    return (Value && *Value) ? std::string(Value) : std::string(Fallback);
}

inline std::string GetEnv(std::initializer_list<const char*> Names) {
    for (const char* Name : Names) {
        if (const std::string Value = GetEnv(Name); !Value.empty()) return Value;
    }
    return {};
}

inline constexpr uint32_t NexTokenSize = 0x25Cu;

bool GetEnvFlag(const char* Name, bool Fallback = false);
bool GetEnvFlag(std::initializer_list<const char*> Names, bool Fallback = false);
std::filesystem::path ExeDirectory();
uint64_t SteadyNowNs();
bool IsValidIpv4(std::string_view Address);
bool IsValidUrl(std::string_view Url);
std::u16string ToMiiName(std::string_view Utf8, std::u16string_view Fallback);
void FillNexToken(uint8_t* Out, std::string_view Token, std::string_view Password, std::string_view Host,
                  uint16_t Port);

struct HostMemoryStats {
    uint64_t WorkingSetBytes{0};
    uint64_t PrivateBytes{0};
    uint64_t AvailableBytes{0};
    uint64_t TotalBytes{0};
};

HostMemoryStats QueryHostMemoryStats();

// Byte-swap helpers.
constexpr uint16_t ByteSwap16(uint16_t Value) noexcept {
    return static_cast<uint16_t>((Value << 8) | (Value >> 8));
}

constexpr uint32_t ByteSwap32(uint32_t Value) noexcept {
    if (std::is_constant_evaluated()) {
        return ((Value & 0x000000FFu) << 24) | ((Value & 0x0000FF00u) << 8) | ((Value & 0x00FF0000u) >> 8) |
               ((Value & 0xFF000000u) >> 24);
    }
#if defined(_MSC_VER)
    return _byteswap_ulong(Value);
#else
    return __builtin_bswap32(Value);
#endif
}

constexpr uint64_t ByteSwap64(uint64_t Value) noexcept {
    if (std::is_constant_evaluated()) {
        return ((Value & 0x00000000000000FFull) << 56) | ((Value & 0x000000000000FF00ull) << 40) |
               ((Value & 0x0000000000FF0000ull) << 24) | ((Value & 0x00000000FF000000ull) << 8) |
               ((Value & 0x000000FF00000000ull) >> 8) | ((Value & 0x0000FF0000000000ull) >> 24) |
               ((Value & 0x00FF000000000000ull) >> 40) | ((Value & 0xFF00000000000000ull) >> 56);
    }
#if defined(_MSC_VER)
    return _byteswap_uint64(Value);
#else
    return __builtin_bswap64(Value);
#endif
}

} // namespace SplatPortEngine::Utils
