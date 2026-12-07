// The receive front end against ARDOP_Win's own, stage by stage: replays
// ProcessNewSamples' receive half (FEC, unconnected) exactly as
// ardopwin-harness trace does and compares every event in
// tests/vectors/ardop_win_trace/receive_trace.json (leader, symbol sync,
// frame sync, frame type, and the buffer state when the body is complete).

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ardop/core/demodulator.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/modulator.hpp"
#include "support/json.hpp"
#include "support/sha256.hpp"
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
    static_assert(sizeof bits == sizeof d);
    std::memcpy(&d, &bits, sizeof d);
    return d;
}

struct Event {
    int block = 0;
    std::string name;
    // Only the fields the event carries are compared.
    int rptr = 0, snDb = 0, mfsReadPtr = 0, filteredLength = 0, leaderRcvdMs = 0, frameType = 0, quality = 0;
    bool ok = false;
    double offset = 0;
    std::string filteredSha, dataHex;
};

Event makeEvent(int block, std::string name) {
    Event e;
    e.block = block;
    e.name = std::move(name);
    return e;
}

// Trace.vb's TraceSamples, with the frame body left undecoded.
std::vector<Event> replay(const std::vector<std::int16_t>& wav, int leaderMs) {
    const Modulator modulator;
    const auto frozen = std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
    Demodulator demod(modulator.leaderTemplate(), ReceiveSettings{}, [frozen] { return frozen; });
    const FrameTypeContext context;  // FEC, DISC: session ID 0xFF

    std::vector<std::int32_t> padded(6000, 0);
    padded.insert(padded.end(), wav.begin(), wav.end());
    padded.resize(padded.size() + 12000, 0);

    enum class State { SearchingForLeader, AcquireSymbolSync, AcquireFrameSync, AcquireFrameType, AcquireFrame };
    State state = State::SearchingForLeader;
    std::vector<std::int32_t> rcvd;
    int rptr = 0;
    double offsetHz = 0;
    int sn = 0;
    int frameType = -1;
    int samplesToComplete = 0;
    std::vector<Event> events;

    const auto discard = [&] {
        rcvd.erase(rcvd.begin(), rcvd.begin() + std::min<std::ptrdiff_t>(rptr, static_cast<std::ptrdiff_t>(rcvd.size())));
        rptr = 0;
    };
    const auto filtered = [&] { return ardop::test::sha256Hex(std::span(demod.filteredMixedSamples())); };
    const auto filteredLength = [&] { return static_cast<int>(demod.filteredMixedSamples().size()); };

    int block = 0;
    for (std::size_t start = 0; start < padded.size(); start += 1024, ++block) {
        const std::size_t n = std::min<std::size_t>(1024, padded.size() - start);
        for (std::size_t i = 0; i < n; ++i) rcvd.push_back(std::clamp(padded[start + i], -32768, 32767));
        do {
            if (state == State::SearchingForLeader) {
                while (state == State::SearchingForLeader && rptr + 1200 <= static_cast<int>(rcvd.size())) {
                    if (demod.searchForLeader(rcvd, rptr, offsetHz, sn)) {
                        Event e = makeEvent(block, "leader");
                        e.rptr = rptr;
                        e.offset = offsetHz;
                        e.snDb = sn;
                        events.push_back(e);
                        demod.initializeMixedSamples();
                        state = State::AcquireSymbolSync;
                    }
                }
                if (state == State::SearchingForLeader) {
                    discard();
                    break;
                }
            }
            if (state == State::AcquireSymbolSync) {
                demod.mixNcoFilter(rcvd, rptr, offsetHz);
                if (filteredLength() - demod.mfsReadPtr() > 720) {
                    const bool ok = demod.acquireSymbolFraming();
                    Event e = makeEvent(block, "symbolSync");
                    e.ok = ok;
                    e.mfsReadPtr = demod.mfsReadPtr();
                    e.filteredLength = filteredLength();
                    e.filteredSha = filtered();
                    events.push_back(e);
                    if (ok) {
                        state = State::AcquireFrameSync;
                    } else {
                        discard();
                        demod.clearAllMixedSamples();
                        state = State::SearchingForLeader;
                        break;
                    }
                }
            }
            if (state == State::AcquireFrameSync) {
                demod.mixNcoFilter(rcvd, rptr, offsetHz);
                if (demod.acquireFrameSync()) {
                    Event e = makeEvent(block, "frameSync");
                    e.mfsReadPtr = demod.mfsReadPtr();
                    e.leaderRcvdMs = demod.leaderReceivedMs();
                    e.filteredLength = filteredLength();
                    e.filteredSha = filtered();
                    events.push_back(e);
                    state = State::AcquireFrameType;
                } else if (demod.mfsReadPtr() > 24 * leaderMs) {
                    Event e = makeEvent(block, "frameSyncTimeout");
                    e.mfsReadPtr = demod.mfsReadPtr();
                    events.push_back(e);
                    discard();
                    demod.clearAllMixedSamples();
                    state = State::SearchingForLeader;
                }
            }
            if (state == State::AcquireFrameType) {
                demod.mixNcoFilter(rcvd, rptr, offsetHz);
                frameType = demod.acquireFrameType(context, offsetHz);
                if (frameType == -2) break;
                Event e = makeEvent(block, "frameType");
                e.frameType = frameType;
                e.mfsReadPtr = demod.mfsReadPtr();
                e.filteredLength = filteredLength();
                e.filteredSha = filtered();
                e.quality = demod.lastReceivedFrameQuality();
                events.push_back(e);
                if (frameType == -1) {
                    state = State::SearchingForLeader;
                    demod.clearAllMixedSamples();
                    discard();
                } else {
                    samplesToComplete = ardop::core::samplesToComplete(static_cast<std::uint8_t>(frameType));
                    state = State::AcquireFrame;
                }
            }
            if (state == State::AcquireFrame) {
                demod.mixNcoFilter(rcvd, rptr, offsetHz);
                if (filteredLength() - demod.mfsReadPtr() >= samplesToComplete + 240) {
                    Event e = makeEvent(block, "decode");
                    e.mfsReadPtr = demod.mfsReadPtr();
                    e.filteredLength = filteredLength();
                    e.filteredSha = filtered();
                    e.frameType = frameType;
                    const auto decoded = demod.decodeFrame(frameType, DecodeContext{});
                    e.ok = decoded.ok;
                    e.dataHex = ardop::test::toHex(decoded.data);
                    e.quality = demod.lastReceivedFrameQuality();
                    events.push_back(e);
                    state = State::SearchingForLeader;
                    demod.clearAllMixedSamples();
                    discard();
                }
            }
        } while (false);
    }
    return events;
}

}  // namespace

TEST_CASE("Receive front end matches ARDOP_Win stage by stage on every traced WAV") {
    const fs::path vectors(ARDOP_VECTOR_DIR);
    const auto trace = Json::parse(slurp(vectors / "ardop_win_trace" / "receive_trace.json"));
    const auto& files = trace["files"].array;
    REQUIRE(files.size() == 297);
    int matched = 0;
    int decodesChecked = 0;
    for (const auto& file : files) {
        const std::string name = file["file"].string;
        CAPTURE(name);
        const auto wav = ardop::test::readWav(vectors / name);
        REQUIRE(wav.has_value());
        const auto events = replay(wav->samples, 240);
        const auto& expected = file["events"].array;
        CHECK(events.size() == expected.size());
        bool same = events.size() == expected.size();
        for (std::size_t i = 0; i < std::min(events.size(), expected.size()); ++i) {
            const auto& got = events[i];
            const auto& want = expected[i];
            CAPTURE(i);
            const std::string kind = want["event"].string;
            REQUIRE(got.name == kind);
            const auto check = [&](bool ok, const char* what) {
                INFO(std::string(what));
                CHECK(ok);
                same = same && ok;
            };
            check(got.block == want["block"].asInt(), "block");
            if (kind == "leader") {
                check(got.rptr == want["rptr"].asInt(), "rptr");
                // ARDOP_Win's own runtimes disagree in the last bits of the offset
                // (.NET 3.5 x86 vs .NET 10, up to 2.2e-13 Hz); nothing downstream does.
                check(std::fabs(got.offset - fromBits(want["offsetBits"].string)) < 1e-9, "offset");
                check(got.snDb == want["snDb"].asInt(), "snDb");
            } else {
                check(got.mfsReadPtr == want["mfsReadPtr"].asInt(), "mfsReadPtr");
            }
            if (kind == "symbolSync") check(got.ok == want["ok"].boolean, "ok");
            if (kind == "frameSync") check(got.leaderRcvdMs == want["leaderRcvdMs"].asInt(), "leaderRcvdMs");
            if (kind == "symbolSync" || kind == "frameSync" || kind == "frameType" || kind == "decode") {
                check(got.filteredLength == want["filteredLength"].asInt(), "filteredLength");
                check(got.filteredSha == want["filteredSha"].string, "filteredSha");
            }
            if (kind == "frameType") {
                check(got.frameType == want["frameType"].asInt(), "frameType");
                check(got.quality == want["lastRcvdFrameQuality"].asInt(), "quality");
            }
            if (kind == "decode") {
                ++decodesChecked;
                check(got.ok == want["ok"].boolean, "decode ok");
                check(got.dataHex == want["dataHex"].string, "data");
                check(got.quality == want["lastRcvdFrameQuality"].asInt(), "decode quality");
            }
        }
        if (same) ++matched;
    }
    CHECK(matched == 297);
    CHECK(decodesChecked == 284);
}

TEST_CASE("Front end pieces outside the trace") {
    // Update4FSKConstellation leaves the quality alone without 10 symbols.
    CHECK(fsk4Quality(std::vector<std::int32_t>(36, 1)) == -1);
    CHECK(fsk4Quality(std::vector<std::int32_t>(42, 1)) == -1);
    // All energy in one tone: radius 42, distance 1 per symbol, quality 98.
    std::vector<std::int32_t> clean(40, 0);
    for (std::size_t i = 0; i < 40; i += 4) clean[i + (i / 4) % 4] = 1000;
    CHECK(fsk4Quality(clean) == 98);
    // Silence: no radius, distance 43, quality floored at 0.
    CHECK(fsk4Quality(std::vector<std::int32_t>(40, 0)) == 0);

    // Goertzel of a bin-centred tone gives its amplitude; out of range gives 0.
    std::vector<std::int32_t> tone(240);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<std::int32_t>(std::lround(1000 * std::cos(2 * 3.141592653589793 * 30 * static_cast<double>(i) / 240)));
    const auto b = goertzel(tone, 0, 240, 30);
    CHECK(std::hypot(b.real, b.imag) == doctest::Approx(1000).epsilon(0.001));
    const auto none = goertzel(tone, 1, 240, 30);
    CHECK(none.real == 0);
    CHECK(none.imag == 0);
    CHECK(goertzelWindowed(tone, 0, 240, 30, hammingWindow(239)).real == 0);  // wrong window length

    // No leader in silence: the search steps one symbol at a time.
    const Modulator modulator;
    Demodulator demod(modulator.leaderTemplate());
    std::vector<std::int32_t> silence(2400, 0);
    int ptr = 0, sn = 0;
    double offset = 0;
    CHECK_FALSE(demod.searchForLeader(silence, ptr, offset, sn));
    CHECK(ptr == 240);
    ptr = 1201;
    CHECK_FALSE(demod.searchForLeader(silence, ptr, offset, sn));
    CHECK(ptr == 1201);  // fewer than 1200 samples left: no step
}

namespace {
// Tone magnitudes for a frame type sent as ARDOP does: byte 1 XOR 0, byte 2
// XOR the session ID, each 4 symbols plus a parity symbol.  A byte of -1 is
// noise (all four tones equal).
std::array<std::int32_t, 40> toneMagsFor(int byte1Type, int byte2Type, std::uint8_t sessionId) {
    std::array<std::int32_t, 40> mags{};
    const auto fill = [&](std::size_t first, int type, std::uint8_t id) {
        for (std::size_t j = 0; j < 5; ++j) {
            const std::size_t base = first + 4 * j;
            if (type < 0) {
                for (std::size_t k = 0; k < 4; ++k) mags[base + k] = 250;
                continue;
            }
            const auto t = static_cast<std::uint8_t>(type);
            const unsigned tone = j < 4 ? (static_cast<unsigned>(t ^ id) >> (6 - 2 * j)) & 3u : computeTypeParity(t);
            mags[base + tone] = 1000;
        }
    };
    fill(0, byte1Type, 0x00);
    fill(20, byte2Type, sessionId);
    return mags;
}
}  // namespace

TEST_CASE("Frame type decisions outside FEC, with the adopted classic fixes") {
    int dataType = -1;
    for (const std::uint8_t t : validFrameTypes())
        if (isDataFrame(t)) {
            dataType = t;
            break;
        }
    REQUIRE(dataType >= 0);

    FrameTypeContext unconnected;
    auto d = minimalDistanceFrameType(toneMagsFor(0x29, 0x29, 0xFF), unconnected);
    CHECK(d.frameType == 0x29);
    CHECK(d.refreshesTuning);
    // A data frame from a session with another ID: first byte only, no refresh.
    d = minimalDistanceFrameType(toneMagsFor(dataType, dataType, 0x42), unconnected);
    CHECK(d.frameType == dataType);
    CHECK_FALSE(d.refreshesTuning);

    FrameTypeContext pending;
    pending.pending = true;
    pending.pendingSessionId = 0x42;
    CHECK(minimalDistanceFrameType(toneMagsFor(0x2D, 0x2D, 0x42), pending).frameType == 0x2D);  // both copies agree
    // One copy says ConRejBusy/ConRejBW, the other is noise: rejected (2026-10-26 fix).
    CHECK(minimalDistanceFrameType(toneMagsFor(0x2D, -1, 0x42), pending).frameType == -1);
    CHECK(minimalDistanceFrameType(toneMagsFor(-1, 0x2E, 0x42), pending).frameType == -1);
    // Any other single clean copy is accepted without refreshing the tuning.
    d = minimalDistanceFrameType(toneMagsFor(0x29, -1, 0x42), pending);
    CHECK(d.frameType == 0x29);
    CHECK_FALSE(d.refreshesTuning);
    // Awaiting the ConAck, data frames are not candidates (2026-10-27 fix).
    CHECK(minimalDistanceFrameType(toneMagsFor(dataType, dataType, 0x42), pending).frameType == dataType);
    pending.awaitingConAck = true;
    CHECK(minimalDistanceFrameType(toneMagsFor(dataType, dataType, 0x42), pending).frameType != dataType);

    FrameTypeContext connected;
    connected.connected = true;
    connected.sessionId = 0x42;
    d = minimalDistanceFrameType(toneMagsFor(dataType, -1, 0x42), connected);  // one clean copy, minimum distances compared
    CHECK(d.frameType == dataType);
    CHECK(d.refreshesTuning);
    CHECK(minimalDistanceFrameType(toneMagsFor(0x29, -1, 0x42), connected).frameType == -1);  // critical types need both
}

TEST_CASE("PSK and 16QAM pieces outside the trace") {
    // GoertzelRealImagHanning's window: 0 at both ends, 1 in the middle.
    const auto w = hanningWindow(121);
    CHECK(w[0] == 0.0);
    CHECK(w[60] == doctest::Approx(1.0));
    CHECK(w[120] == doctest::Approx(0.0));

    // UpdatePhaseConstellation: element 0 is the reference and is skipped.
    const std::vector<std::int16_t> mags(5, 100);
    CHECK(phaseQuality(std::vector<std::int16_t>{0, 1571, -1571, 3142, 0}, mags, Modulation::PSK4) == 100);
    // Every symbol a quarter of the decision distance off (pi/8 in 4PSK): 50.
    CHECK(phaseQuality(std::vector<std::int16_t>(5, 393), mags, Modulation::PSK4) == 50);
    CHECK(phaseQuality(std::vector<std::int16_t>(1, 0), std::vector<std::int16_t>(1, 100), Modulation::PSK4) == 0);
    CHECK(phaseQuality(std::vector<std::int16_t>(5, 0), std::vector<std::int16_t>{100, 100, -1, 100, 100},
                       Modulation::PSK4) == 0);
    // 16QAM: two clean rings, no phase error.
    CHECK(phaseQuality(std::vector<std::int16_t>(5, 0), std::vector<std::int16_t>{0, 100, 50, 100, 50},
                       Modulation::QAM16) == 100);
    // 16QAM with one ring only: upstream returns before computing a quality.
    CHECK(phaseQuality(std::vector<std::int16_t>(5, 0), mags, Modulation::QAM16) == 0);

    // CorrectPhaseForTuningOffset: a constant offset is removed either way.
    std::vector<std::int16_t> constant(40, -100);
    correctPhaseForTuningOffset(constant, Modulation::PSK4);
    CHECK(std::ranges::all_of(constant, [](std::int16_t p) { return p == 0; }));
    // A negative drift (-50 to -148 mrad): 1.0.2.9 only removes the average,
    // upstream's 2026-10-10 fix removes the ramp.
    std::vector<std::int16_t> drift(40);
    for (std::size_t i = 0; i < drift.size(); ++i)
        drift[i] = static_cast<std::int16_t>(std::lrint(-50 - 100.0 * static_cast<double>(i) / 40));
    auto legacy = drift, fixed = drift;
    correctPhaseForTuningOffset(legacy, Modulation::PSK4, false);
    correctPhaseForTuningOffset(fixed, Modulation::PSK4, true);
    const auto worst = [](const std::vector<std::int16_t>& v) {
        int m = 0;
        for (const auto p : v) m = std::max(m, std::abs(static_cast<int>(p)));
        return m;
    };
    CHECK(worst(legacy) > 40);
    CHECK(worst(fixed) < 20);
}
