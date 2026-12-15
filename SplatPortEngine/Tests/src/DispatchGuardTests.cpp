#include "Core/Dispatch.hpp"

#include <catch2/catch_test_macros.hpp>

namespace SplatPortEngine::Tests {

TEST_CASE("Unhandled dispatch abort guard bounds null loops without stopping normal stubs", "[runtime][dispatch]") {
    using namespace Runtime;

    REQUIRE_FALSE(ShouldAbortUnhandled(0u, 1u, false));
    REQUIRE_FALSE(ShouldAbortUnhandled(0u, NullDispatchAbortThreshold - 1u, false));
    REQUIRE(ShouldAbortUnhandled(0u, NullDispatchAbortThreshold, false));
    REQUIRE(ShouldAbortUnhandled(0u, NullDispatchAbortThreshold + 100u, false));

    REQUIRE_FALSE(ShouldAbortUnhandled(0x029203BCu, 1u, false));
    REQUIRE_FALSE(ShouldAbortUnhandled(0x029203BCu, NullDispatchAbortThreshold, false));

    REQUIRE(ShouldAbortUnhandled(0x029203BCu, 1u, true));
    REQUIRE(ShouldAbortUnhandled(0u, 1u, true));
}

} // namespace SplatPortEngine::Tests
