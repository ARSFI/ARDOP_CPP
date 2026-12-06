#include <doctest/doctest.h>

#include <string_view>

#include "ardop/core/version.hpp"

TEST_CASE("The port follows ARDOP_Win 1.0.2.9 (bc11cb3)") {
    CHECK(ardop::kUpstreamVersion == "1.0.2.9");
    CHECK(ardop::kUpstreamCommit == "bc11cb3");
    CHECK(ardop::versionDescription().find("ARDOP_Win 1.0.2.9") != std::string_view::npos);
}
