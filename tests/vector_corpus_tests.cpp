// Sanity checks on the shared test-vector corpus (docs/VECTORS.md): every
// WAV has a JSON sidecar and is 12 kHz 16-bit mono with audio in it.
// Decoding the vectors starts in milestone M2.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "ardop/audio/audio_port.hpp"
#include "support/wav.hpp"

namespace fs = std::filesystem;

namespace {
std::string slurp(const fs::path& path) {
    std::ifstream file(path);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
}  // namespace

TEST_CASE("Every vector is a 12 kHz 16-bit mono WAV with a complete JSON sidecar") {
    const fs::path root = ARDOP_VECTOR_DIR;
    REQUIRE(fs::is_directory(root));

    int count = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (entry.path().extension() != ".wav") continue;
        ++count;
        CAPTURE(entry.path().string());

        const auto wav = ardop::test::readWav(entry.path());
        REQUIRE_MESSAGE(wav.has_value(), (wav ? std::string() : wav.error()));
        CHECK(wav->sampleRate == ardop::audio::kModemSampleRate);
        CHECK(wav->channels == 1);
        CHECK(wav->bitsPerSample == 16);
        CHECK(wav->samples.size() > 1'000);

        fs::path sidecar = entry.path();
        sidecar.replace_extension(".json");
        REQUIRE(fs::exists(sidecar));
        const std::string json = slurp(sidecar);
        for (const char* key : {"\"frameName\"", "\"frameType\"", "\"sessionIdentifier\"", "\"payloadHex\"",
                                "\"payloadLength\"", "\"sampleRate\"", "\"source\""}) {
            CAPTURE(key);
            CHECK(json.find(key) != std::string::npos);
        }
    }
    CHECK(count >= 307);  // 137 ardop_win + 80 noisy + 80 channel + 10 ardopcf
}

TEST_CASE("ARDOP_Win vectors carry their provenance and expected decode") {
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardop_win";
    REQUIRE(fs::is_directory(dir));
    int count = 0;
    int rsExcess = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        ++count;
        CAPTURE(entry.path().string());
        const std::string json = slurp(entry.path());
        for (const char* key : {"\"formatVersion\": 1", "\"upstreamCommit\": \"bc11cb3", "\"samplesSha256\"",
                                "\"encodedHex\"", "\"expected\"", "\"leaderMs\": 240"}) {
            CAPTURE(key);
            CHECK(json.find(key) != std::string::npos);
        }
        // Only frames damaged beyond RS capacity fail; everything else,
        // including frames damaged up to the limit, decodes.
        const bool excess = json.find("\"kind\": \"data-rs-excess\"") != std::string::npos;
        rsExcess += excess ? 1 : 0;
        CHECK(json.find(excess ? "\"decodeOK\": false" : "\"decodeOK\": true") != std::string::npos);
    }
    // 36 data frames, each also RS-correctable and RS-excess, + 29 control and special frames
    CHECK(count == 137);
    CHECK(rsExcess == 36);
}
