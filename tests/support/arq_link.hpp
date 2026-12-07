// Two Modems on one simulated channel, on a shared clock, faster than real
// time (tests/arq_tests.cpp, tests/arq_channel_tests.cpp).
//
// Every 40 ms tick each station plays 480 samples, the other station hears
// them in 1024-sample capture blocks, and both poll.  By default the channel
// is quiet and exact: each station hears the other's samples as played.
// Each direction can instead have impairments (ardop::channel: Watterson
// fading, frequency offset, clock error, applied to each frame as it starts
// playing), continuous white noise at an S:N in 3 kHz relative to the frame
// being heard, and fades (windows of simulated time with no signal).
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ardop/channel/channel.hpp"
#include "ardop/protocol/modem.hpp"

namespace ardop::test::arq {

using namespace ardop::protocol;
using namespace std::chrono_literals;

struct Host final : HostSink {
    std::vector<std::string> commands;
    std::vector<std::uint8_t> arq;  // ARQ data, concatenated
    std::vector<std::uint8_t> fec;  // FEC data, concatenated
    std::vector<std::string> otherData;
    void command(std::string_view text) override { commands.emplace_back(text); }
    void data(std::string_view tag, std::span<const std::uint8_t> bytes) override {
        if (tag == "ARQ")
            arq.insert(arq.end(), bytes.begin(), bytes.end());
        else if (tag == "FEC")
            fec.insert(fec.end(), bytes.begin(), bytes.end());
        else
            otherData.emplace_back(std::string(tag) + std::string(bytes.begin(), bytes.end()));
    }
    [[nodiscard]] bool saw(std::string_view text) const { return std::ranges::find(commands, text) != commands.end(); }
    [[nodiscard]] bool sawPrefix(std::string_view text) const {
        return std::ranges::any_of(commands, [&](const std::string& c) { return c.starts_with(text); });
    }
    [[nodiscard]] long count(std::string_view text) const {
        return static_cast<long>(std::ranges::count_if(commands, [&](const std::string& c) { return c == text; }));
    }
};

struct Radio final : Transmitter {
    std::deque<std::int16_t> onAir;  // what is still to be played
    bool playing = false;
    std::vector<std::int16_t> frame;  // the frame now playing, whole
    int plays = 0;                    // frames started
    bool stopped = false;             // playback cut short since the last tick
    bool play(std::span<const std::int16_t> samples) override {
        onAir.assign(samples.begin(), samples.end());
        frame.assign(samples.begin(), samples.end());
        playing = true;
        ++plays;
        return true;
    }
    void stop() override {
        onAir.clear();
        playing = false;
        stopped = true;
    }
};

struct Station {
    Host host;
    Radio radio;
    Modem modem;
    std::vector<std::int16_t> heard;  // capture accumulator
    std::vector<std::string> sent;    // names of the frames played, in order
    Station(Settings s, const std::function<TimePoint()>& clock) : modem(std::move(s), host, radio, clock) {
        modem.codecStarted();
    }
    [[nodiscard]] long sentCount(std::string_view prefix) const {
        return static_cast<long>(std::ranges::count_if(sent, [&](const std::string& n) { return n.starts_with(prefix); }));
    }
};

inline Settings stationSettings(std::string call, std::string bw = "500MAX") {
    Settings s;
    s.callsign = std::move(call);
    s.gridSquare = "FN31pr";
    s.protocolMode = ProtocolMode::arq;
    s.arqBandwidth = std::move(bw);
    s.leaderLength = 160;
    return s;
}

/// One direction of the channel.
struct Path {
    std::optional<channel::FadingProfile> fading;
    double offsetHz = 0;
    double clockPpm = 0;
    int snDb = 99;  // in 3 kHz; above 30, no noise
    std::vector<std::pair<TimePoint, TimePoint>> fades;  // no signal in these windows

    // State.
    std::deque<double> incoming;  // the impaired frame still to arrive
    double noiseSigma = 0;
    std::uint64_t frameSeed = 1;
    channel::SplitMix64 noise{7};

    [[nodiscard]] bool impaired() const { return fading || offsetHz != 0 || clockPpm != 0 || snDb <= 30; }
    [[nodiscard]] bool faded(TimePoint t) const {
        return std::ranges::any_of(fades, [&](const auto& w) { return t >= w.first && t <= w.second; });
    }
    void frameStarted(const std::vector<std::int16_t>& samples) {
        const std::vector<std::int32_t> wide(samples.begin(), samples.end());
        channel::ChannelSettings cs;  // no noise here: it is added continuously
        cs.fading = fading;
        cs.offsetHz = offsetHz;
        cs.clockPpm = clockPpm;
        cs.seed = frameSeed++;
        const auto out = channel::apply(wide, cs);
        incoming.assign(out.begin(), out.end());
        if (snDb <= 30) {
            double sum = 0;
            for (const auto v : samples) sum += static_cast<double>(v) * v;
            const double rms = samples.empty() ? 0 : std::sqrt(sum / static_cast<double>(samples.size()));
            // White noise over 6 kHz: half its power falls in 3 kHz.
            noiseSigma = rms * std::sqrt(2.0 / std::pow(10.0, snDb / 10.0));
        }
    }
    /// The next `n` samples heard at the far end.
    std::vector<std::int16_t> take(std::size_t n, TimePoint t) {
        std::vector<std::int16_t> out(n, 0);
        const bool gone = faded(t);
        for (std::size_t i = 0; i < n; ++i) {
            double v = 0;
            if (!incoming.empty()) {
                v = gone ? 0 : incoming.front();
                incoming.pop_front();
            }
            if (noiseSigma > 0) v += noiseSigma * noise.gaussian();
            out[i] = static_cast<std::int16_t>(std::clamp(std::lround(v), -32700L, 32700L));
        }
        return out;
    }
};

struct Link {
    TimePoint t = TimePoint{} + 24h;
    Station a, b;
    Path ab, ba;       // a -> b, b -> a
    bool cut = false;  // nothing gets through (a station goes off the air)
    Link(Settings sa, Settings sb) : a(std::move(sa), [this] { return t; }), b(std::move(sb), [this] { return t; }) {}

    static std::vector<std::int16_t> playOut(Station& s, Path& path, TimePoint t) {
        std::vector<std::int16_t> out(480, 0);
        if (s.radio.stopped) {
            s.radio.stopped = false;
            path.incoming.clear();
        }
        if (static_cast<int>(s.sent.size()) < s.radio.plays) {
            s.sent.push_back(s.modem.lastWaveName());
            if (path.impaired()) path.frameStarted(s.radio.frame);
        }
        if (s.radio.playing) {
            const auto n = std::min<std::size_t>(480, s.radio.onAir.size());
            std::copy_n(s.radio.onAir.begin(), n, out.begin());
            s.radio.onAir.erase(s.radio.onAir.begin(), s.radio.onAir.begin() + static_cast<std::ptrdiff_t>(n));
            if (s.radio.onAir.empty()) {
                s.radio.playing = false;
                s.modem.playbackFinished();
            }
        }
        if (path.impaired()) return path.take(out.size(), t);
        if (path.faded(t)) std::ranges::fill(out, std::int16_t{0});
        return out;
    }
    static void hear(Station& s, const std::vector<std::int16_t>& audio) {
        s.heard.insert(s.heard.end(), audio.begin(), audio.end());
        while (s.heard.size() >= 1024) {
            s.modem.capture(std::span(s.heard).first(1024));
            s.heard.erase(s.heard.begin(), s.heard.begin() + 1024);
        }
    }
    void tick() {
        t += 40ms;
        auto fromA = playOut(a, ab, t);
        auto fromB = playOut(b, ba, t);
        if (cut) {
            std::ranges::fill(fromA, std::int16_t{0});
            std::ranges::fill(fromB, std::int16_t{0});
        }
        hear(b, fromA);
        hear(a, fromB);
        a.modem.poll();
        b.modem.poll();
    }
    /// Ticks until `done` or `limit` of simulated time; true if done.
    bool runUntil(const std::function<bool()>& done, std::chrono::seconds limit) {
        for (const auto end = t + limit; t < end;) {
            tick();
            if (done()) return true;
        }
        return false;
    }
    void run(std::chrono::milliseconds d) {
        for (const auto end = t + d; t < end;) tick();
    }
    /// Connect a to b with `data` queued at a; true once both are connected.
    bool connect(std::span<const std::uint8_t> data, std::chrono::seconds limit = 30s) {
        a.modem.outbound().add(data);
        if (!a.modem.sendArqConnectRequest(a.modem.settings().callsign, b.modem.settings().callsign)) return false;
        return runUntil([&] { return a.modem.connected() && b.modem.connected(); }, limit);
    }
};

inline std::vector<std::uint8_t> payload(int n, int seed) {
    std::vector<std::uint8_t> b(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) b[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((i * 131 + seed * 17 + 7) & 0xFF);
    return b;
}

inline bool bothDisc(Link& l) {
    return l.a.modem.protocolState() == ProtocolState::disc && l.b.modem.protocolState() == ProtocolState::disc;
}

}  // namespace ardop::test::arq
