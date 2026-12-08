// A modem with stand-in host, radio and clock for the fuzz targets, as the
// tests build one (tests/host_tests.cpp), with playback that finishes at the
// next poll so a target can run the modem through its transmissions.
#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "ardop/host/command_processor.hpp"
#include "ardop/protocol/modem.hpp"

namespace ardop::fuzz {

struct NullHost final : protocol::HostSink {
    std::size_t commands = 0, dataBytes = 0;
    void command(std::string_view) override { ++commands; }
    void data(std::string_view, std::span<const std::uint8_t> bytes) override { dataBytes += bytes.size(); }
};

struct InstantRadio final : protocol::Transmitter {
    bool playing = false;
    bool play(std::span<const std::int16_t>) override {
        playing = true;
        return true;
    }
    void stop() override { playing = false; }
};

struct NullEnvironment final : host::Environment {
    std::string captureDevices() const override { return "Microphone (USB Audio CODEC)"; }
    std::string playbackDevices() const override { return "Speakers (USB Audio CODEC)"; }
};

inline protocol::Settings stationSettings(protocol::ProtocolMode mode, std::string callsign) {
    protocol::Settings s;
    s.callsign = std::move(callsign);
    s.gridSquare = "FN31pr";
    s.protocolMode = mode;
    return s;
}

/// One station: the modem, a command processor on it, and a clock that
/// only moves when the target says.
struct Station {
    protocol::TimePoint t = protocol::TimePoint{} + std::chrono::hours(24);
    NullHost host;
    InstantRadio radio;
    NullEnvironment env;
    host::HostSettings hostSettings;
    protocol::Modem modem;
    host::CommandProcessor processor{modem, host, env, hostSettings};

    /// The conformance vectors' calls are W1AW>K1ABC, so a K1ABC station
    /// answers the ConReq vectors.
    explicit Station(protocol::ProtocolMode mode, std::string callsign = "W1AW")
        : modem(stationSettings(mode, std::move(callsign)), host, radio, [this] { return t; }) {
        modem.setWallClock([] { return std::chrono::system_clock::time_point{} + std::chrono::hours(24 * 365 * 56); });
        modem.codecStarted();
    }

    /// Time passes; a frame being played has finished; MainPoll runs.
    void advance(std::chrono::milliseconds dt) {
        t += dt;
        if (radio.playing) {
            radio.playing = false;
            modem.playbackFinished();
        }
        modem.poll();
    }
};

}  // namespace ardop::fuzz
