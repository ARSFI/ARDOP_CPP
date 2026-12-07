#include "ardop/channel/thresholds.hpp"

#include <algorithm>
#include <chrono>
#include <span>
#include <utility>

#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/frame_receiver.hpp"

namespace ardop::channel::thresholds {

namespace {

constexpr std::uint8_t kFecSession = 0xFF;  // upstream's FEC session ID (1.0.2.9)
constexpr std::uint8_t kArqSession = 0x5A;  // SwiftARDOP's ARQ_SESSION
constexpr int kLeaderMs = 240;              // SwiftARDOP: 12 leader symbols
constexpr std::size_t kSilence = 6000;      // 0.5 s either side

core::Samples framed(const core::Modulator& modulator, const core::EncodedFrame& encoded) {
    const auto body = modulator.modulate(encoded, {kLeaderMs, 0});
    core::Samples out(kSilence, 0);
    if (body) out.insert(out.end(), body->begin(), body->end());
    out.resize(out.size() + kSilence, 0);
    return out;
}

core::FrameTypeContext session() {
    core::FrameTypeContext c;
    c.connected = true;
    c.sessionId = kArqSession;
    return c;
}

std::vector<std::uint8_t> payload(std::uint8_t frameType, std::size_t n) {
    SplitMix64 random(frameType);
    std::vector<std::uint8_t> out(n);
    for (auto& b : out) b = static_cast<std::uint8_t>(random.next() >> 56);
    return out;
}

class Listener final : public core::FrameReceiver::Listener {
public:
    explicit Listener(const Case& c) : case_(c) {}
    bool decoded = false;
    core::FrameTypeContext frameTypeContext() override { return case_.context; }
    void frameReceived(int frameType, const core::DecodedFrame& frame) override {
        decoded = decoded || (frame.ok && case_.accept(frameType, frame));
    }

private:
    const Case& case_;
};

}  // namespace

std::vector<Case> classicCases(const core::Modulator& modulator) {
    std::vector<Case> cases;
    for (const auto type : core::validFrameTypes()) {
        if (!core::isDataFrame(type)) continue;
        const auto info = core::frameParameters(type);
        const auto n = static_cast<std::size_t>(info->baud == 600 ? info->dataLength
                                                                  : info->dataLength * info->numCarriers);
        auto data = payload(type, n);
        const auto encoded = core::encodeDataFrame(type, data, kFecSession);
        cases.push_back({std::string(core::frameName(type)), framed(modulator, *encoded), {},
                         [type, data](int t, const core::DecodedFrame& f) { return t == type && f.data == data; }});
    }

    const auto add = [&](std::string name, const std::optional<core::EncodedFrame>& encoded,
                         core::FrameTypeContext context, std::function<bool(const core::DecodedFrame&)> fields) {
        const std::uint8_t type = (*encoded)[0];
        cases.push_back({std::move(name), framed(modulator, *encoded), context,
                         [type, fields = std::move(fields)](int t, const core::DecodedFrame& f) {
                             return t == type && fields(f);
                         }});
    };
    const auto any = [](const core::DecodedFrame&) { return true; };
    add("ConReq500M", core::encodeConRequest("K1ABC", "W1XYZ", "500M"), {},
        [](const core::DecodedFrame& f) { return f.caller == "K1ABC" && f.target == "W1XYZ"; });
    add("ConReq2000F", core::encodeConRequest("K1ABC", "W1XYZ-7", "2000F"), {},
        [](const core::DecodedFrame& f) { return f.caller == "K1ABC" && f.target == "W1XYZ-7"; });
    add("Ping", core::encodePing("K1ABC", "W1XYZ"), {},
        [](const core::DecodedFrame& f) { return f.caller == "K1ABC" && f.target == "W1XYZ"; });
    add("IDFrame", core::encodeIdFrame("K1ABC", "FM19ab"), {},
        [](const core::DecodedFrame& f) { return f.callId == "K1ABC"; });
    add("ConAck500", core::encodeConAckWithTiming(0x3A, 240, kArqSession), session(),
        [](const core::DecodedFrame& f) { return f.timingMs == 240; });
    add("PingAck", core::encodePingAck(0x3D, 12, 80), {},
        [](const core::DecodedFrame& f) { return f.snDb == 12 && f.quality == 80; });
    add("DataACK", core::encodeDataAck(90, kArqSession), session(), any);
    add("DataNAK", core::encodeDataNak(50, kArqSession), session(), any);
    add("BREAK", core::encodeControl(0x23, kArqSession), session(), any);
    add("IDLE", core::encodeControl(0x24, kArqSession), session(), any);
    add("DISC", core::encodeControl(0x29, kArqSession), session(), any);
    add("END", core::encodeControl(0x2C, kArqSession), session(), any);
    add("ConRejBusy", core::encodeControl(0x2D, kArqSession), session(), any);
    add("ConRejBW", core::encodeControl(0x2E, kArqSession), session(), any);
    return cases;
}

bool decodes(const Case& c, const ChannelSettings& channel, const core::ReceiveSettings& receive) {
    const auto noisy = ardop::channel::apply(c.transmission, channel);
    std::vector<std::int16_t> audio(kSilence, 0);
    for (const auto s : noisy) audio.push_back(static_cast<std::int16_t>(std::clamp(s, -32768, 32767)));
    audio.resize(audio.size() + 2 * kSilence, 0);

    static const core::Modulator modulator;
    const auto frozen = std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
    core::FrameReceiver receiver(
        core::Demodulator(modulator.leaderTemplate(), receive, [frozen] { return frozen; }));
    Listener listener(c);
    for (std::size_t start = 0; start < audio.size() && !listener.decoded; start += 1024)
        receiver.process(std::span(audio).subspan(start, std::min<std::size_t>(1024, audio.size() - start)),
                         listener);
    return listener.decoded;
}

Counts measure(const Case& c, const Sweep& sweep, bool stopEarly) {
    Counts counts;
    bool stopped = false;
    for (int sn = sweep.high; sn >= sweep.low; sn -= 2) {
        int n = 0;
        if (!stopped) {
            auto channel = sweep.channel;
            channel.snDb = sn;
            for (int seed = 1; seed <= sweep.tries; ++seed) {
                channel.seed = static_cast<std::uint64_t>(seed);
                n += decodes(c, channel, sweep.receive) ? 1 : 0;
            }
            stopped = stopEarly && n * 5 < 4 * sweep.tries;
        }
        counts[sn] = n;
    }
    return counts;
}

std::optional<int> threshold(const Counts& counts, int tries) {
    std::optional<int> best;
    for (auto it = counts.rbegin(); it != counts.rend(); ++it) {
        if (it->second * 5 < 4 * tries) break;
        best = it->first;
    }
    return best;
}

std::optional<Reference> swiftArdop(const std::string& name) {
    // SwiftARDOP PORTING.md, "Weak-signal measurements", SwiftARDOP RX column.
    static const std::vector<std::pair<std::string, Reference>> table = {
        {"ConReq500M", {-6, -6}},
        {"4FSK.200.50S", {-8, -6}},
        {"4FSK.500.100S", {-4, -4}},
        {"4FSK.500.100", {-4, -4}},
        // SwiftARDOP refines the 600 baud symbol timing (its PORTING.md,
        // refine600BaudTiming); without it +14 dB (600) and +30 dB (600S).
        {"4FSK.2000.600S", {8, 8, "refine600BaudTiming"}},
        {"4FSK.2000.600", {8, 8, "refine600BaudTiming"}},
        {"4PSK.200.100S", {-4, -4}},
        {"4PSK.200.100", {-4, -4}},
        {"8PSK.200.100", {2, 2}},
        {"16QAM.200.100", {2, 2}},
        {"4PSK.500.100", {0, 0}},
        {"8PSK.500.100", {6, 6}},
        {"16QAM.500.100", {8, 8}},
        {"4PSK.1000.100", {4, 4}},
        {"8PSK.1000.100", {10, 10}},
        {"16QAM.1000.100", {12, 14}},
        {"4PSK.2000.100", {6, 8}},
        {"8PSK.2000.100", {14, 16}},
        {"16QAM.2000.100", {16, 18}},
    };
    // Data frames are listed without their .E/.O suffix.
    std::string key = name;
    if (key.ends_with(".E") || key.ends_with(".O")) key.resize(key.size() - 2);
    for (const auto& [n, r] : table)
        if (n == key) return r;
    // Every other control frame: -8 dB.
    static constexpr std::string_view controls[] = {"ConReq2000F", "Ping",  "IDFrame", "ConAck500",  "PingAck",
                                                    "DataACK",     "DataNAK", "BREAK", "IDLE",       "DISC",
                                                    "END",         "ConRejBusy", "ConRejBW"};
    if (std::ranges::find(controls, key) != std::end(controls)) return Reference{-8, -8};
    return std::nullopt;
}

}  // namespace ardop::channel::thresholds
