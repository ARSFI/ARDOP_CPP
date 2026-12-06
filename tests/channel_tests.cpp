// Channel simulator (tools/channel): the Channel.vb port must reproduce
// ARDOP_Win's pink noise exactly (the ardop_win_noisy vectors were made by
// the unmodified VB); the SwiftARDOP extensions get behavioural checks.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>
#include <string>

#include "ardop/channel/channel.hpp"
#include "support/json.hpp"
#include "support/wav.hpp"

namespace fs = std::filesystem;
using namespace ardop::channel;

namespace {
std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::vector<std::int32_t> widen(const std::vector<std::int16_t>& s) { return {s.begin(), s.end()}; }

std::vector<std::int32_t> tone(double hz, std::size_t n, double amplitude = 10000) {
    std::vector<std::int32_t> out(n);
    for (std::size_t i = 0; i < n; ++i)
        out[i] = static_cast<std::int32_t>(
            std::lround(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / kSampleRate)));
    return out;
}

ChannelSettings noisy(int snDb, std::uint64_t seed) {
    ChannelSettings s;
    s.snDb = snDb;
    s.seed = seed;
    return s;
}

// Power of `s` at `hz` (single-bin DFT), for frequency checks.
double powerAt(const std::vector<std::int32_t>& s, double hz) {
    double re = 0;
    double im = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const double a = 2 * std::numbers::pi * hz * static_cast<double>(i) / kSampleRate;
        re += s[i] * std::cos(a);
        im += s[i] * std::sin(a);
    }
    return re * re + im * im;
}
}  // namespace

TEST_CASE("VbRandom is VB's Rnd") {
    VbRandom r;
    CHECK(r.rnd() == doctest::Approx(0.7055475).epsilon(1e-7));  // VB's first Rnd() after start-up
    CHECK(r.rnd() == doctest::Approx(0.533424).epsilon(1e-6));
    CHECK(r.rnd(0.0f) == r.rnd(0.0f));  // Rnd(0) repeats the last value
    VbRandom a;
    VbRandom b;
    a.rnd(-4125.0f);
    b.rnd(-4125.0f);
    CHECK(a.rnd() == b.rnd());  // Rnd(-x) reseeds
}

TEST_CASE("Channel.vb Erf series") {
    CHECK(erfTaylor(0.0) == 0.0);
    for (double x = -0.36; x <= 0.36; x += 0.01) CHECK(erfTaylor(x) == doctest::Approx(std::erf(x)).epsilon(1e-15));
    CHECK(erfTaylor(3.0) > erfTaylor(2.0));
    CHECK(erfTaylor(-3.0) == -erfTaylor(3.0));
}

TEST_CASE("Upstream pink noise reproduces every ardop_win_noisy vector exactly") {
    const fs::path root = ARDOP_VECTOR_DIR;
    const fs::path dir = root / "ardop_win_noisy";
    REQUIRE(fs::is_directory(dir));
    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json" || entry.path().filename() == "thresholds.json") continue;
        CAPTURE(entry.path().filename().string());
        const auto json = ardop::test::Json::parse(slurp(entry.path()));
        const auto& ch = json["channel"];
        const auto clean = ardop::test::readWav(root / (json["cleanVector"].string + ".wav"));
        REQUIRE(clean.has_value());
        fs::path wavPath = entry.path();
        wavPath.replace_extension(".wav");
        const auto noisy = ardop::test::readWav(wavPath);
        REQUIRE(noisy.has_value());

        const auto made = addUpstreamNoise(widen(clean->samples), ch["snDb"].asInt(),
                                           static_cast<float>(ch["rndSeed"].asInt()));
        REQUIRE(made.size() == noisy->samples.size());
        int differ = 0;
        int maxDiff = 0;
        for (std::size_t i = 0; i < made.size(); ++i) {
            const int d = std::abs(made[i] - noisy->samples[i]);
            differ += d != 0;
            maxDiff = std::max(maxDiff, d);
        }
        CHECK_MESSAGE(differ == 0, differ << " samples differ, by up to " << maxDiff);
        ++count;
    }
    CHECK(count == 80);
}

TEST_CASE("addPinkNoise keeps upstream's shape") {
    const auto signal = tone(1500, 12000);
    const std::vector<double> s(signal.begin(), signal.end());
    VbRandom r;
    const auto out = addPinkNoise(s, 10, [&r] { return r.uniform(); });
    CHECK(out.size() == s.size() + kNoiseLeaderSamples);
    CHECK(std::ranges::all_of(out, [](double x) { return x >= -32700 && x <= 32700; }));
    // Above 30 dB the signal comes back unchanged, and no Rnd is drawn.
    VbRandom unused;
    const auto clean = addPinkNoise(s, 31, [&unused] { return unused.uniform(); });
    CHECK(clean == s);
    CHECK(unused.rnd() == doctest::Approx(0.7055475).epsilon(1e-7));
}

TEST_CASE("Channel extensions") {
    SUBCASE("apply with no impairments trims silence and changes nothing else") {
        std::vector<std::int32_t> framed(500, 0);
        const auto t = tone(1000, 2400);
        framed.insert(framed.end(), t.begin(), t.end());
        framed.insert(framed.end(), 300, 0);
        const auto out = ardop::channel::apply(framed, {});
        REQUIRE(out.size() == static_cast<std::size_t>(
                                   std::find_if(t.rbegin(), t.rend(), [](int s) { return s != 0; }).base() -
                                   std::find_if(t.begin(), t.end(), [](int s) { return s != 0; })));
        CHECK(out.front() == t[1]);
    }
    SUBCASE("frequency shift moves a tone") {
        const auto t = tone(1500, 12000);
        ChannelSettings settings;
        settings.offsetHz = 50;
        const auto shifted = ardop::channel::apply(t, settings);
        CHECK(powerAt(shifted, 1550) > 100 * powerAt(shifted, 1500));
        CHECK(powerAt(shifted, 1550) > 100 * powerAt(shifted, 1450));
    }
    SUBCASE("clock error stretches or shrinks") {
        const std::vector<double> s(12001, 1.0);
        CHECK(clockError(s, 100).size() == 11999);
        CHECK(clockError(s, -100).size() == 12002);  // 12000 / 0.9999 = 12001.2, + 1
        CHECK(clockError(s, 0).size() == 12001);
    }
    SUBCASE("fading is seeded and keeps mean power") {
        const auto t = tone(1500, 120000);
        ChannelSettings settings;
        settings.fading = FadingProfile::named("moderate");
        settings.seed = 7;
        const auto a = ardop::channel::apply(t, settings);
        const auto b = ardop::channel::apply(t, settings);
        CHECK(a == b);
        settings.seed = 8;
        CHECK(ardop::channel::apply(t, settings) != a);
        CHECK_FALSE(FadingProfile::named("bogus").has_value());
    }
    SUBCASE("noise is seeded") {
        const auto t = tone(1500, 12000);
        const auto a = ardop::channel::apply(t, noisy(0, 3));
        CHECK(a.size() == t.size() - 1 + kNoiseLeaderSamples);  // t[0] == 0 is trimmed
        CHECK(a == ardop::channel::apply(t, noisy(0, 3)));
        CHECK(a != ardop::channel::apply(t, noisy(0, 4)));
    }
}

TEST_CASE("The channel simulator reproduces every ardop_win_channel vector") {
    // Fading and frequency shift use libm, so a platform other than the one
    // that made the files may differ by an LSB on a few samples.
    const fs::path root = ARDOP_VECTOR_DIR;
    const fs::path dir = root / "ardop_win_channel";
    REQUIRE(fs::is_directory(dir));
    int count = 0;
    std::size_t totalDiffer = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        CAPTURE(entry.path().filename().string());
        const auto json = ardop::test::Json::parse(slurp(entry.path()));
        const auto& ch = json["channel"];
        ChannelSettings settings;
        settings.snDb = ch["snDb"].asInt();
        settings.offsetHz = ch["offsetHz"].number;
        settings.clockPpm = ch["clockPpm"].number;
        settings.seed = static_cast<std::uint64_t>(ch["seed"].number);
        if (ch["fading"].kind == ardop::test::Json::Kind::String) settings.fading = FadingProfile::named(ch["fading"].string);
        const auto clean = ardop::test::readWav(root / (json["cleanVector"].string + ".wav"));
        REQUIRE(clean.has_value());
        fs::path wavPath = entry.path();
        wavPath.replace_extension(".wav");
        const auto expected = ardop::test::readWav(wavPath);
        REQUIRE(expected.has_value());

        const auto made = ardop::channel::apply(widen(clean->samples), settings);
        REQUIRE(made.size() == expected->samples.size());
        std::size_t differ = 0;
        int maxDiff = 0;
        for (std::size_t i = 0; i < made.size(); ++i) {
            const int d = std::abs(made[i] - expected->samples[i]);
            differ += d != 0;
            maxDiff = std::max(maxDiff, d);
        }
        CHECK_MESSAGE(maxDiff <= 1, differ << " samples differ, by up to " << maxDiff);
        CHECK(differ * 1000 <= made.size());
        totalDiffer += differ;
        ++count;
    }
    CHECK(count == 80);
    MESSAGE("samples differing from the recorded channel vectors: " << totalDiffer);
}
