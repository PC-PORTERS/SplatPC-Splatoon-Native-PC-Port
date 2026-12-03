#pragma once

#include <cstdint>
#include <string_view>

namespace SplatPortEngine::Runtime::Cafe {

struct DynLoadExport {
    enum class Kind : uint32_t { Code = 0, Data = 1 };
    std::string_view Name;
    Kind ExportKind{Kind::Code};
    uint32_t GuestAddress{0};
};

} // namespace SplatPortEngine::Runtime::Cafe
