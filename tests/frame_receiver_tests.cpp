// FrameReceiver end to end: every vector WAV through the receive state
// machine as an unconnected FEC receiver, against what ARDOP_Win's receiver
// reported in the sidecar's `expected` (docs/VECTORS.md).  The stage-by-stage
// comparison is in receive_trace_tests.cpp.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ardop/core/demodulator.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/frame_receiver.hpp"
#include "ardop/core/modulator.hpp"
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

struct Received {
    int frameType = -1;
    DecodedFrame frame;
};

class Collect final : public FrameReceiver::Listener {
public:
    std::vector<Received> frames;
    void frameReceived(int frameType, const DecodedFrame& frame) override { frames.push_back({frameType, frame}); }
};

struct Outcome {
    std::vector<Received> frames;
    int lastRcvdFrameQuality = 0;
};

// As `ardopwin-harness decode`: 0.5 s of silence, the WAV, 1 s of silence,
// in 1024-sample capture blocks, on a fresh receiver.
Outcome decode(const fs::path& wav, ReceiveSettings settings = {}) {
    const auto samples = ardop::test::readWav(wav);
    REQUIRE(samples.has_value());
    const Modulator modulator;
    const auto frozen = std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
    FrameReceiver receiver(Demodulator(modulator.leaderTemplate(), settings, [frozen] { return frozen; }));
    Collect listener;
    std::vector<std::int16_t> padded(6000, 0);
    padded.insert(padded.end(), samples->samples.begin(), samples->samples.end());
    padded.resize(padded.size() + 12000, 0);
    for (std::size_t start = 0; start < padded.size(); start += 1024)
        receiver.process(std::span(padded).subspan(start, std::min<std::size_t>(1024, padded.size() - start)),
                         listener);
    return {listener.frames, receiver.demodulator().lastReceivedFrameQuality()};
}

// What upstream's FEC receiver hands the host for a decoded frame: the tag
// and the data (ProcessRcvdFECDataFrame, AddTagToDataAndSendToHost).
std::string hostBlock(const Received& r) {
    const auto type = static_cast<std::uint8_t>(r.frameType);
    std::string tag;
    if (isDataFrame(type))
        tag = "FEC";
    else if (r.frameType == 0x30)
        tag = r.frame.ok ? "IDF" : "ERR";
    else
        return {};
    std::vector<std::uint8_t> bytes(tag.begin(), tag.end());
    bytes.insert(bytes.end(), r.frame.data.begin(), r.frame.data.end());
    return ardop::test::toHex(bytes);
}

}  // namespace

TEST_CASE("FrameReceiver decodes every vector as ARDOP_Win does") {
    const fs::path vectors(ARDOP_VECTOR_DIR);
    std::vector<fs::path> sidecars;
    for (const char* dir : {"ardop_win", "ardop_win_noisy", "ardop_win_channel"})
        for (const auto& entry : fs::directory_iterator(vectors / dir))
            if (entry.path().extension() == ".json" && entry.path().filename() != "thresholds.json")
                sidecars.push_back(entry.path());
    std::sort(sidecars.begin(), sidecars.end());
    REQUIRE(sidecars.size() == 297);

    std::map<std::string, Outcome> clean;  // cleanVector -> its decode here
    int agree = 0, decodedOk = 0, hostChecked = 0;
    for (const auto& sidecar : sidecars) {
        const auto meta = Json::parse(slurp(sidecar));
        const auto& want = meta["expected"];
        const std::string name = sidecar.parent_path().filename().string() + "/" + sidecar.stem().string();
        CAPTURE(name);
        const auto got = decode(fs::path(sidecar).replace_extension(".wav"));

        const int wantFrames = want.find("frames") ? want["frames"].asInt() : 1;
        bool ok = static_cast<int>(got.frames.size()) == wantFrames;
        CHECK(static_cast<int>(got.frames.size()) == wantFrames);
        if (got.frames.empty()) {
            CHECK(want["quality"].asInt() == -1);  // nothing posted
            if (ok) ++agree;
            continue;
        }
        const auto& last = got.frames.back();
        CHECK(got.lastRcvdFrameQuality == want["lastRcvdFrameQuality"].asInt());
        CHECK(got.lastRcvdFrameQuality == want["quality"].asInt());
        ok = ok && got.lastRcvdFrameQuality == want["lastRcvdFrameQuality"].asInt();

        // decodeOK: for an impaired copy, accepted as the clean frame (same
        // type and data); otherwise the receiver's own verdict.
        bool accepted = last.frame.ok;
        if (const Json* cleanName = meta.find("cleanVector")) {
            auto it = clean.find(cleanName->string);
            if (it == clean.end())
                it = clean.emplace(cleanName->string, decode(vectors / (cleanName->string + ".wav"))).first;
            REQUIRE(it->second.frames.size() == 1);
            const auto& ref = it->second.frames.back();
            accepted = accepted && last.frameType == ref.frameType && last.frame.data == ref.frame.data;
        }
        CHECK(accepted == want["decodeOK"].boolean);
        ok = ok && accepted == want["decodeOK"].boolean;
        if (accepted) ++decodedOk;

        // Data the FEC receiver hands the host.
        if (last.frame.ok && !want["hostData"].array.empty() && !hostBlock(last).empty()) {
            CHECK(hostBlock(last) == want["hostData"].array.back().string);
            ok = ok && hostBlock(last) == want["hostData"].array.back().string;
            ++hostChecked;
        }
        // A clean data frame decodes to its payload.
        if (const Json* payload = meta.find("payloadHex");
            payload && last.frame.ok && !meta.find("cleanVector") && isDataFrame(static_cast<std::uint8_t>(last.frameType)))
            CHECK(ardop::test::toHex(last.frame.data) == payload->string);
        if (ok) ++agree;
    }
    CHECK(agree == 297);
    MESSAGE("accepted " << decodedOk << " of 297; host data checked on " << hostChecked);
}

TEST_CASE("FrameReceiver decodes the ardopcf captures as ARDOP_Win does") {
    // ARDOP_Win decodes 9 of the 10 (tests/vectors/README.md): the 600 baud
    // 4FSK.2000.600.E is detected but fails, as upstream's 600 baud timing
    // puts ardopcf's long 600 baud frames at the RS limit.
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardopcf";
    int files = 0, decoded = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        const auto meta = Json::parse(slurp(entry.path()));
        const std::string name = meta["frameName"].string;
        CAPTURE(name);
        const auto got = decode(fs::path(entry.path()).replace_extension(".wav"));
        ++files;
        REQUIRE(got.frames.size() == 1);
        CHECK(got.frames[0].frameType == meta["frameType"].asInt());
        if (got.frames[0].frame.ok) {
            ++decoded;
            CHECK(ardop::test::toHex(got.frames[0].frame.data) == meta["payloadHex"].string);
        } else {
            CHECK(name == "4FSK.2000.600.E");
        }
    }
    CHECK(files == 10);
    CHECK(decoded == 9);
}

TEST_CASE("refine600BaudTiming (plan 05 item 11) on every 600 baud vector and capture") {
    // SwiftARDOP's timing refinement is a receive-only deviation, off by
    // default.  With it on, every 600 baud WAV ARDOP_Win decodes must still
    // decode to the same data; the ones it fails may now decode.
    const fs::path vectors(ARDOP_VECTOR_DIR);
    ReceiveSettings refined;
    refined.refine600BaudTiming = true;
    int files = 0, both = 0, gained = 0, lost = 0;
    std::string gainedNames;
    for (const char* dir : {"ardop_win", "ardop_win_noisy", "ardop_win_channel", "ardopcf"}) {
        for (const auto& entry : fs::directory_iterator(vectors / dir)) {
            const auto name = entry.path().filename().string();
            if (entry.path().extension() != ".wav" || name.find("_600") == std::string::npos) continue;
            CAPTURE(name);
            ++files;
            const auto upstream = decode(entry.path());
            const auto withRefinement = decode(entry.path(), refined);
            const bool upOk = !upstream.frames.empty() && upstream.frames.back().frame.ok;
            const bool refOk = !withRefinement.frames.empty() && withRefinement.frames.back().frame.ok;
            if (upOk && refOk) {
                ++both;
                CHECK(withRefinement.frames.back().frame.data == upstream.frames.back().frame.data);
                CHECK(withRefinement.frames.back().frameType == upstream.frames.back().frameType);
            } else if (refOk) {
                ++gained;
                gainedNames += std::string(dir) + "/" + name + " ";
            } else if (upOk) {
                ++lost;
            }
        }
    }
    MESSAGE(files << " 600 baud WAVs: " << both << " decode either way, " << gained << " only with the refinement ("
                  << gainedNames << "), " << lost << " only without");
    CHECK(files == 40);
    CHECK(lost == 0);
    // 2026-12-07: 22 either way; the refinement adds two of ARDOP_Win's
    // isolated noisy failures (+11, +25 dB) and the ardopcf capture it fails.
    CHECK(both == 22);
    CHECK(gained == 3);
}

TEST_CASE("FrameReceiver listener hooks") {
    const fs::path vectors(ARDOP_VECTOR_DIR);
    const auto wav = ardop::test::readWav(vectors / "ardop_win" / "4PSK_200_100_E.wav");
    REQUIRE(wav.has_value());
    // The frame twice, 0.5 s apart, framed by silence.
    std::vector<std::int16_t> audio(6000, 0);
    for (int repeat = 0; repeat < 2; ++repeat) {
        audio.insert(audio.end(), wav->samples.begin(), wav->samples.end());
        audio.resize(audio.size() + 6000, 0);
    }
    audio.resize(audio.size() + 12000, 0);

    struct Hooks final : FrameReceiver::Listener {
        bool discard = false, decode = true;
        int leaders = 0, types = 0, buffered = 0;
        std::vector<Received> frames;
        bool discardInput() override { return discard; }
        void leaderDetected(double, int) override { ++leaders; }
        void frameTypeDetected(int) override { ++types; }
        bool beforeDecode(int) override {
            ++buffered;
            return decode;
        }
        void frameReceived(int frameType, const DecodedFrame& frame) override { frames.push_back({frameType, frame}); }
    };
    const auto run = [&](Hooks& hooks) {
        const Modulator modulator;
        const auto frozen = std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
        FrameReceiver receiver(Demodulator(modulator.leaderTemplate(), ReceiveSettings{}, [frozen] { return frozen; }));
        for (std::size_t start = 0; start < audio.size(); start += 1024)
            receiver.process(std::span(audio).subspan(start, std::min<std::size_t>(1024, audio.size() - start)), hooks);
        CHECK(receiver.state() == FrameReceiver::State::searchingForLeader);
    };

    SUBCASE("back-to-back frames both decode") {
        Hooks hooks;
        run(hooks);
        CHECK(hooks.leaders == 2);
        REQUIRE(hooks.frames.size() == 2);
        CHECK(hooks.frames[0].frame.ok);
        CHECK(hooks.frames[1].frame.ok);
        CHECK(hooks.frames[0].frame.data == hooks.frames[1].frame.data);
    }
    SUBCASE("discardInput (FECSend) ignores everything") {
        Hooks hooks;
        hooks.discard = true;
        run(hooks);
        CHECK(hooks.leaders == 0);
        CHECK(hooks.frames.empty());
    }
    SUBCASE("beforeDecode can drop a buffered frame") {
        Hooks hooks;
        hooks.decode = false;
        run(hooks);
        CHECK(hooks.types == 2);
        CHECK(hooks.buffered == 2);
        CHECK(hooks.frames.empty());
    }
}
