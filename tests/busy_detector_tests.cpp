// The busy detector against ARDOP_Win's (tests/vectors/ardop_win_busy,
// `ardopwin-harness busy-table`), block by block on capture time.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ardop/channel/channel.hpp"
#include "ardop/core/fft_ooura.hpp"
#include "ardop/core/busy_detector.hpp"
#include "support/json.hpp"
#include "support/wav.hpp"

namespace fs = std::filesystem;
using namespace ardop::core;
using ardop::test::Json;

namespace {

std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

double fromBits(const std::string& hex) {
    const std::uint64_t bits = std::stoull(hex, nullptr, 16);
    double d = 0;
    std::memcpy(&d, &bits, sizeof d);
    return d;
}

// ExtractARQBandwidth for the strings the table uses.
int bandwidthOf(const std::string& arq) { return std::stoi(arq); }

bool close(double a, double b) { return a == b || std::fabs(a - b) <= 1e-9 * std::max(std::fabs(a), std::fabs(b)); }

}  // namespace

TEST_CASE("Busy detector matches ARDOP_Win block by block") {
    const fs::path vectors(ARDOP_VECTOR_DIR);
    const auto table = Json::parse(slurp(vectors / "ardop_win_busy" / "busy_cases.json"));
    const auto& cases = table["cases"].array;
    REQUIRE(cases.size() == 72);

    int exactAverages = 0, averages = 0, agree = 0;
    for (const auto& c : cases) {
        const std::string frame = c["frame"].string;
        const int snDb = c["snDb"].asInt(), seed = c["rndSeed"].asInt(), busyDet = c["busyDet"].asInt();
        const int switchBlock = c["switchBlock"].asInt();
        std::vector<std::string> bws;
        for (const auto& b : c["arqBandwidth"].array) bws.push_back(b.string);
        CAPTURE(frame);
        CAPTURE(snDb);
        CAPTURE(bws.back());
        CAPTURE(busyDet);

        const auto wav = ardop::test::readWav(vectors / "ardop_win" / (frame + ".wav"));
        REQUIRE(wav.has_value());
        std::vector<std::int32_t> padded(12000, 0);
        padded.insert(padded.end(), wav->samples.begin(), wav->samples.end());
        padded.resize(padded.size() + 84000, 0);
        const auto noisy = ardop::channel::addUpstreamNoise(padded, snDb, static_cast<float>(seed));
        std::vector<std::int16_t> input(noisy.size());
        std::transform(noisy.begin(), noisy.end(), input.begin(),
                       [](std::int32_t s) { return static_cast<std::int16_t>(std::clamp(s, -32768, 32767)); });

        // Capture time: block k starts at k * 1024 / 12000 s (100 ns ticks, as the harness).
        const auto base = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
        std::chrono::steady_clock::time_point now = base;
        const auto ticks = [](int k) {
            return static_cast<std::int64_t>(std::llround(k * 1024.0 * 1e7 / 12000));
        };
        BusyDetector detector([&] { return now; });
        BusySpectrum spectrum;
        const int blocks = c["blocks"].asInt();
        REQUIRE(blocks == static_cast<int>(input.size() / 1024));
        std::string raw, busy;
        bool same = true;
        for (int k = 0; k < blocks; ++k) {
            now = base + std::chrono::nanoseconds(100 * ticks(k));
            const auto bins = spectrum.feed(std::span(input).subspan(static_cast<std::size_t>(k) * 1024, 1024));
            REQUIRE(bins.has_value());
            const int bw = bandwidthOf(switchBlock >= 0 && k >= switchBlock ? bws[1] : bws[0]);
            const bool b = detector.detect(*bins, busyTuneLines(bw, 100), bw, busyDet);
            raw += detector.rawBusy() ? '1' : '0';
            busy += b ? '1' : '0';
            const double wantN = fromBits(c["avgNarrowBits"].array[static_cast<std::size_t>(k)].string);
            const double wantW = fromBits(c["avgWideBits"].array[static_cast<std::size_t>(k)].string);
            averages += 2;
            exactAverages += (detector.averageNarrow() == wantN) + (detector.averageWide() == wantW);
            if (!close(detector.averageNarrow(), wantN) || !close(detector.averageWide(), wantW)) {
                CAPTURE(k);
                CHECK(detector.averageNarrow() == doctest::Approx(wantN).epsilon(1e-9));
                CHECK(detector.averageWide() == doctest::Approx(wantW).epsilon(1e-9));
                same = false;
            }
        }
        CHECK(raw == c["raw"].string);
        CHECK(busy == c["busy"].string);
        if (same && raw == c["raw"].string && busy == c["busy"].string) ++agree;
    }
    CHECK(agree == 72);
    MESSAGE("averages bit-exact: " << exactAverages << " of " << averages);
}

TEST_CASE("Busy detector pieces") {
    // FFT of a bin-centred cosine: amplitude n/2 in that bin and its mirror.
    std::vector<double> re(64), im(64, 0), outRe(64), outIm(64);
    for (std::size_t i = 0; i < re.size(); ++i) re[i] = std::cos(2 * 3.141592653589793 * 5 * static_cast<double>(i) / 64);
    fourierTransform(64, re, im, outRe, outIm);
    CHECK(outRe[5] == doctest::Approx(32));
    CHECK(outRe[59] == doctest::Approx(32));
    CHECK(std::fabs(outRe[6]) < 1e-9);
    // The inverse gets the input back; a size that is not a power of two does nothing.
    std::vector<double> backRe(64), backIm(64);
    fourierTransform(64, outRe, outIm, backRe, backIm, true);
    CHECK(backRe[7] == doctest::Approx(re[7]));
    std::vector<double> untouched(48, -1.0), untouched2(48, -1.0);
    fourierTransform(48, re, im, untouched, untouched2);
    CHECK(untouched[0] == -1.0);

    // Tune lines: 500 Hz and 100 Hz tuning range give +/-30 bins about bin 103,
    // 2000 Hz +/-94; they are clamped to bins 3 .. 203.
    CHECK(busyTuneLines(500, 100).low == 73);
    CHECK(busyTuneLines(500, 100).high == 133);
    CHECK(busyTuneLines(2000, 100).low == 9);
    CHECK(busyTuneLines(2000, 100).high == 197);
    CHECK(busyTuneLines(2000, 400).low == 3);
    CHECK(busyTuneLines(2000, 400).high == 203);

    // ClearBusy drops a held busy at once and restarts the averages.
    auto now = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
    BusyDetector detector([&] { return now; });
    BusySpectrum::Bins loud{};
    loud.fill(1.0);
    for (std::size_t i = 100; i < 108; ++i) loud[i] = 1000.0;
    for (int k = 0; k < 3; ++k) detector.detect(loud, busyTuneLines(500, 100), 500, 5);
    CHECK(detector.busy());
    detector.clear();
    CHECK_FALSE(detector.busy());
    CHECK(detector.lastBusyClear() == now + std::chrono::milliseconds(610));
}
