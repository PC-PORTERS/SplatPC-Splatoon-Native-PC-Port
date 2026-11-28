#include "Utils.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Utils::Detail {

bool IsTerminal(FILE* Stream) {
#if defined(_WIN32)
    return _isatty(_fileno(Stream)) != 0;
#else
    return ::isatty(::fileno(Stream)) != 0;
#endif
}

void EnableVirtualTerminal() {
#if defined(_WIN32)
    static std::once_flag Once;
    std::call_once(Once, [] {
        const DWORD Handles[] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
        for (DWORD HandleId : Handles) {
            HANDLE Handle = GetStdHandle(HandleId);
            DWORD Mode = 0;
            if (Handle != INVALID_HANDLE_VALUE && GetConsoleMode(Handle, &Mode)) {
                SetConsoleMode(Handle, Mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
            }
        }
    });
#endif
}

bool DetectColor() {
    if (const char* NoColor = std::getenv("NO_COLOR"); NoColor && *NoColor) return false;
    if (const char* Forced = std::getenv("SPLATPORT_COLOR"); Forced && *Forced) return std::strcmp(Forced, "0") != 0;
    if (const char* LegacyForced = std::getenv("RBREW_COLOR"); LegacyForced && *LegacyForced) {
        return std::strcmp(LegacyForced, "0") != 0;
    }
    if (const char* Term = std::getenv("TERM"); Term && std::strcmp(Term, "dumb") == 0) return false;
    EnableVirtualTerminal();
    return IsTerminal(stderr);
}

LogLevel ParseLogLevel(const char* Name) {
    if (!Name || !*Name) return LogLevel::Info;
    if (std::strcmp(Name, "debug") == 0) return LogLevel::Debug;
    if (std::strcmp(Name, "info") == 0) return LogLevel::Info;
    if (std::strcmp(Name, "warning") == 0 || std::strcmp(Name, "warn") == 0) return LogLevel::Warning;
    if (std::strcmp(Name, "error") == 0) return LogLevel::Error;
    if (std::strcmp(Name, "fatal") == 0) return LogLevel::Fatal;
    if (std::strcmp(Name, "off") == 0 || std::strcmp(Name, "none") == 0) return LogLevel::Off;
    return LogLevel::Info;
}

bool& ColorFlag() {
    static bool Enabled = DetectColor();
    return Enabled;
}

LogLevel& MinimumLevel() {
    static LogLevel Level = [] {
        if (const char* Env = std::getenv("SPLATPORT_LOG_LEVEL"); Env && *Env) return ParseLogLevel(Env);
        if (const char* LegacyEnv = std::getenv("RBREW_LOG_LEVEL"); LegacyEnv && *LegacyEnv) {
            return ParseLogLevel(LegacyEnv);
        }
        return LogLevel::Info;
    }();
    return Level;
}

std::mutex& OutputMutex() {
    static std::mutex Mutex;
    return Mutex;
}

const char* LevelName(LogLevel Level) {
    switch (Level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARN";
    case LogLevel::Error: return "ERROR";
    case LogLevel::Fatal: return "FATAL";
    default: return "OFF";
    }
}

const char* LevelColor(LogLevel Level) {
    switch (Level) {
    case LogLevel::Debug: return "\033[90m";
    case LogLevel::Info: return "\033[36m";
    case LogLevel::Warning: return "\033[33m";
    case LogLevel::Error: return "\033[31m";
    case LogLevel::Fatal: return "\033[1;31m";
    default: return "";
    }
}

void EmitFormatted(LogLevel Level, const char* Tag, std::string_view Message) {
    std::lock_guard<std::mutex> Lock(OutputMutex());
    if (ColorFlag()) {
        std::fprintf(stderr, "%s[%s]\033[0m", LevelColor(Level), LevelName(Level));
        if (Tag && *Tag) std::fprintf(stderr, " \033[90m[%s]\033[0m", Tag);
    } else {
        std::fprintf(stderr, "[%s]", LevelName(Level));
        if (Tag && *Tag) std::fprintf(stderr, " [%s]", Tag);
    }
    std::fputc(' ', stderr);
    std::fwrite(Message.data(), 1, Message.size(), stderr);
    if (Message.empty() || Message.back() != '\n') std::fputc('\n', stderr);
    std::fflush(stderr);
}

} // namespace SplatPortEngine::Utils::Detail

namespace SplatPortEngine::Utils {

void Logger::SetLevel(LogLevel Level) {
    Detail::MinimumLevel() = Level;
}
LogLevel Logger::GetLevel() {
    return Detail::MinimumLevel();
}
void Logger::SetColorEnabled(bool Enabled) {
    Detail::ColorFlag() = Enabled;
}
bool Logger::IsColorEnabled() {
    return Detail::ColorFlag();
}

void Logger::WriteLine(LogLevel Level, const char* Tag, std::string_view Message) {
    if (Level < Detail::MinimumLevel() || Level == LogLevel::Off) return;
    Detail::EmitFormatted(Level, Tag, Message);
}

void Logger::TraceLog(LogLevel Level, const char* Tag, const char* Format, ...) {
    if (Level < Detail::MinimumLevel() || Level == LogLevel::Off) return;
    std::va_list Args;
    va_start(Args, Format);
    TraceLogArgs(Level, Tag, Format, Args);
    va_end(Args);
}

void Logger::TraceLogArgs(LogLevel Level, const char* Tag, const char* Format, std::va_list Args) {
    if (Level < Detail::MinimumLevel() || Level == LogLevel::Off) return;
    std::va_list Measure;
    va_copy(Measure, Args);
    char StackBuffer[1024];
    const int Needed = std::vsnprintf(StackBuffer, sizeof(StackBuffer), Format, Measure);
    va_end(Measure);

    if (Needed >= 0) {
        if (static_cast<size_t>(Needed) < sizeof(StackBuffer)) {
            Detail::EmitFormatted(Level, Tag, std::string_view(StackBuffer, static_cast<size_t>(Needed)));
        } else {
            std::string Message(static_cast<size_t>(Needed) + 1, '\0');
            std::vsnprintf(Message.data(), Message.size(), Format, Args);
            Message.resize(static_cast<size_t>(Needed));
            Detail::EmitFormatted(Level, Tag, Message);
        }
    }
}

} // namespace SplatPortEngine::Utils
