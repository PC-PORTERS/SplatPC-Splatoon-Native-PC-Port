#include "Utils.hpp"

#if defined(__linux__)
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

} // namespace SplatPortEngine::Utils
