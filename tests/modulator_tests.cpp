// Modulators against the ARDOP_Win vectors: modulating each vector's
// encodedHex must reproduce its WAV sample for sample (docs/VECTORS.md).

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "ardop/core/modulator.hpp"
#include "support/json.hpp"
#include "support/wav.hpp"

namespace fs = std::filesystem;
using namespace ardop::core;

namespace {
std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
}  // namespace

TEST_CASE("Modulating every ARDOP_Win vector reproduces its WAV exactly") {
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardop_win";
    REQUIRE(fs::is_directory(dir));
    const Modulator mod;

    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        CAPTURE(entry.path().filename().string());
        const auto json = ardop::test::Json::parse(slurp(entry.path()));
        const auto encoded = ardop::test::fromHex(json["encodedHex"].string);
        REQUIRE(encoded.size() >= 2);

        fs::path wavPath = entry.path();
        wavPath.replace_extension(".wav");
        const auto wav = ardop::test::readWav(wavPath);
        REQUIRE(wav.has_value());

        ModulationTiming timing;
        if (const auto* leader = json.find("leaderMs")) timing.leaderMs = leader->asInt();
        const auto samples = mod.modulate(encoded, timing);
        REQUIRE(samples.has_value());
        REQUIRE(samples->size() == wav->samples.size());

        const auto mismatch = std::mismatch(samples->begin(), samples->end(), wav->samples.begin(),
                                            [](std::int32_t a, std::int16_t b) { return a == b; });
        if (mismatch.first != samples->end()) {
            const auto at = mismatch.first - samples->begin();
            FAIL_CHECK("first difference at sample " << at << ": " << *mismatch.first << " vs "
                                                     << *mismatch.second);
        }
        ++count;
    }
    CHECK(count == 137);
}

TEST_CASE("Modulators refuse frames they cannot send") {
    const Modulator mod;
    const std::vector<std::uint8_t> qam{0x46, 0xB9};  // 16QAM.200.100.E
    CHECK_FALSE(mod.mod4FskData(qam, {}).has_value());
    CHECK_FALSE(mod.mod4Fsk600BdData(qam, {}).has_value());
    CHECK_FALSE(mod.modPsk(qam, {}).has_value());
    const std::vector<std::uint8_t> unknown{0x2F, 0xD0};
    CHECK_FALSE(mod.modulate(unknown, {}).has_value());
    CHECK_FALSE(mod.modulate(std::vector<std::uint8_t>{}, {}).has_value());
}

TEST_CASE("Two-tone test is 250 leader symbols ending in the sync") {
    const Modulator mod;
    const auto tone = mod.twoToneTest();
    REQUIRE(tone.size() == 250u * 240u);
    // Even symbol count: starts positive; the last symbol repeats the sign of
    // the one before it (the sync inversion).
    const auto sym = [&](std::size_t s, std::size_t n) { return tone[s * 240 + n]; };
    CHECK(sym(0, 5) == -sym(1, 5));
    CHECK(sym(248, 5) == sym(249, 5));
    CHECK(std::abs(sym(0, 5)) > 0);
}
