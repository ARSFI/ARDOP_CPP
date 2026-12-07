// Weak-signal threshold regression (tools/channel thresholds.hpp): the CI
// slice of the sweep `ardop-thresholds` runs in full (nightly).  For one
// frame of each kind, the two S:N steps at and just above SwiftARDOP's
// threshold + 2 dB must decode at least 4 of 5 tries: the M3 exit criterion
// ("within 2 dB of SwiftARDOP's table") at its edge.  docs/PORTING.md has
// the full table.

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "ardop/channel/thresholds.hpp"
#include "ardop/core/modulator.hpp"

namespace th = ardop::channel::thresholds;

namespace {
const std::vector<th::Case>& cases() {
    static const ardop::core::Modulator modulator;
    static const auto all = th::classicCases(modulator);
    return all;
}
// A pointer, not a reference: GCC 14's -Wdangling-reference flags a
// reference returned from a call with a temporary argument.
const th::Case* find(const std::string& name) {
    const auto it = std::ranges::find(cases(), name, &th::Case::name);
    return it == cases().end() ? nullptr : &*it;
}
}  // namespace

TEST_CASE("Threshold sweep: SwiftARDOP's frame set, every one with a reference") {
    CHECK(cases().size() == 50);  // 36 data frames, 14 control frames
    for (const auto& c : cases()) {
        CAPTURE(c.name);
        CHECK(th::swiftArdop(c.name).has_value());
    }
    CHECK(th::swiftArdop("4FSK.2000.600S.E")->swiftOnly != nullptr);
    CHECK(th::swiftArdop("16QAM.2000.100.O")->low == 16);
    CHECK(th::swiftArdop("DataNAK")->high == -8);
}

TEST_CASE("Threshold sweep: upstream's 4-of-5 criterion from the top down") {
    th::Counts c{{-4, 5}, {-2, 3}, {0, 4}, {2, 5}, {4, 5}};
    CHECK(th::threshold(c, 5) == 0);  // -4 passes but -2 below 0 does not
    c[-2] = 4;
    CHECK(th::threshold(c, 5) == -4);
    c[4] = 3;
    CHECK_FALSE(th::threshold(c, 5).has_value());
}

TEST_CASE("Threshold regression: each kind of frame decodes at SwiftARDOP's threshold + 2 dB") {
    for (const char* name : {"DataACK", "ConReq500M", "4FSK.200.50S.E", "4FSK.500.100.O", "4PSK.200.100.E",
                             "8PSK.500.100.E", "16QAM.1000.100.O", "4PSK.2000.100.E", "16QAM.2000.100.E"}) {
        CAPTURE(name);
        const th::Case* c = find(name);
        REQUIRE(c != nullptr);
        const auto ref = th::swiftArdop(name);
        REQUIRE(ref);
        th::Sweep sweep;
        sweep.low = ref->high + 2;
        sweep.high = ref->high + 4;
        const auto counts = th::measure(*c, sweep, false);
        for (const auto& [sn, n] : counts) {
            CAPTURE(sn);
            CHECK(n >= 4);
        }
    }
}
