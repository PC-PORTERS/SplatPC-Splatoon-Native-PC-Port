#include "Utils.hpp"

#include <cstdio>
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
    if (IsEnv("NO_COLOR")) return false;
    if (const std::string Forced = GetEnv("SPLATPORT_COLOR"); !Forced.empty()) return Forced != "0";
    if (GetEnv("TERM") == "dumb") return false;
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
        if (const std::string Env = GetEnv("SPLATPORT_LOG_LEVEL"); !Env.empty()) return ParseLogLevel(Env.c_str());
        return LogLevel::Info;
    }();
    return Level;
}

std::mutex& OutputMutex() {
    static std::mutex Mutex;
    return Mutex;
}

struct LogFileState {
    std::FILE* Handle{nullptr};
    std::string Path;
    bool Initialized{false};
    bool Destroyed{false};

    ~LogFileState() {
        Destroyed = true;
        if (Handle) {
            std::fclose(Handle);
            Handle = nullptr;
        }
    }
};

LogFileState& LogFile() {
    static LogFileState State;
    return State;
}

bool IsDisabledLogPath(std::string_view Path) {
    return Path == "0" || Path == "off" || Path == "none";
}

void OpenLogFileLocked(std::string_view Path) {
    LogFileState& State = LogFile();
    if (State.Destroyed) return;
    if (State.Handle) {
        std::fclose(State.Handle);
        State.Handle = nullptr;
    }
    State.Initialized = true;
    if (Path.empty() || IsDisabledLogPath(Path)) {
        State.Path.clear();
        return;
    }
    State.Path.assign(Path);
    State.Handle = std::fopen(State.Path.c_str(), "wb");
    if (!State.Handle) {
        State.Path.clear();
    }
}

std::FILE* EnsureLogFileLocked() {
    LogFileState& State = LogFile();
    if (State.Destroyed) return nullptr;
    if (!State.Initialized) {
        const std::string EnvPath = GetEnv("SPLATPORT_LOG_FILE");
        OpenLogFileLocked(EnvPath.empty() ? std::string_view("latest.log") : std::string_view(EnvPath));
    }
    return State.Handle;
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

    if (std::FILE* File = EnsureLogFileLocked()) {
        std::fprintf(File, "[%s]", LevelName(Level));
        if (Tag && *Tag) std::fprintf(File, " [%s]", Tag);
        std::fputc(' ', File);
        std::fwrite(Message.data(), 1, Message.size(), File);
        if (Message.empty() || Message.back() != '\n') std::fputc('\n', File);
        std::fflush(File);
    }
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
void Logger::SetLogFile(std::string_view Path) {
    std::lock_guard<std::mutex> Lock(Detail::OutputMutex());
    Detail::OpenLogFileLocked(Path);
}
std::string Logger::GetLogFile() {
    std::lock_guard<std::mutex> Lock(Detail::OutputMutex());
    Detail::EnsureLogFileLocked();
    return Detail::LogFile().Path;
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
