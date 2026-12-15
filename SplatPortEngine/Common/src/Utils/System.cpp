#include "Utils.hpp"

#include <chrono>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/sysinfo.h>
#include <unistd.h>

#include <cstdio>
#endif

namespace SplatPortEngine::Utils {

HostMemoryStats QueryHostMemoryStats() {
    HostMemoryStats Stats{};
#if defined(__linux__)
    struct sysinfo Info{};
    if (sysinfo(&Info) == 0) {
        Stats.TotalBytes = uint64_t(Info.totalram) * Info.mem_unit;
        Stats.AvailableBytes = uint64_t(Info.freeram) * Info.mem_unit;
    }
    if (FILE* File = std::fopen("/proc/self/statm", "r")) {
        unsigned long long SizePages = 0, ResidentPages = 0;
        if (std::fscanf(File, "%llu %llu", &SizePages, &ResidentPages) == 2) {
            const uint64_t Page = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
            Stats.WorkingSetBytes = ResidentPages * Page;
            Stats.PrivateBytes = SizePages * Page;
        }
        std::fclose(File);
    }
#endif
    return Stats;
}

std::filesystem::path ExeDirectory() {
#if defined(_WIN32)
    wchar_t Buf[1024]{};
    const DWORD N = GetModuleFileNameW(nullptr, Buf, 1024);
    if (N > 0 && N < 1024) return std::filesystem::path(Buf).parent_path();
#elif defined(__linux__)
    char Buf[4096]{};
    const ssize_t N = readlink("/proc/self/exe", Buf, sizeof(Buf) - 1);
    if (N > 0) {
        Buf[N] = '\0';
        return std::filesystem::path(Buf).parent_path();
    }
#endif
    return std::filesystem::current_path();
}

uint64_t SteadyNowNs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

} // namespace SplatPortEngine::Utils
