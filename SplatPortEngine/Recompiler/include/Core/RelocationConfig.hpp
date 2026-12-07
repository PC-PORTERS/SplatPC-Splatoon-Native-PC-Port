#pragma once

#include <cstdint>
#include <string>

namespace SplatPortEngine::Recompiler::Core::Relocation {

enum class RelocStatus { Ok, UnknownType, UnresolvedSymbol, OutOfRange, UnalignedTarget, WriteError };

struct RelocResult {
    RelocStatus Status{RelocStatus::Ok};
    std::string Message{};

    bool Ok() const noexcept { return Status == RelocStatus::Ok; }
};

struct RelocConfig {
    bool IgnoreUnknownTypes{false};
    bool IgnoreUnresolvedSymbols{false};
    bool Verbose{false};
};

struct RelocStats {
    uint32_t Applied{0};
    uint32_t SkippedUnknown{0};
    uint32_t SkippedUnresolved{0};
    uint32_t Errors{0};
};

} // namespace SplatPortEngine::Recompiler::Core::Relocation
