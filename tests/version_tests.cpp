#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "ardop/core/version.hpp"

TEST_CASE("The port follows ARDOP_Win 1.0.2.9 (bc11cb3)") {
    CHECK(ardop::kUpstreamVersion == "1.0.2.9");
    CHECK(ardop::kUpstreamCommit == "bc11cb3");
    CHECK(ardop::versionDescription().find("ARDOP_Win 1.0.2.9") != std::string_view::npos);
}

TEST_CASE("Versions: 1.x is ARDOP 1 (2.0 is kept for ARDOP 2), betas are 1.0.0-beta.N") {
    CHECK(ardop::kProtocol == "ARDOP 1");
    CHECK(ardop::kVersion.starts_with("1."));
    CHECK(ardop::versionDescription().starts_with("ARDOP_CPP " + std::string(ardop::kVersion) + " ("));
    CHECK(ardop::versionDescription().find(") - ARDOP 1, parity with ARDOP_Win 1.0.2.9 bc11cb3") !=
          std::string_view::npos);
}
