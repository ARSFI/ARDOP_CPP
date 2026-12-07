// Audio ports with no device: time comes from a clock, at 12 kHz.
//
// PacedAudioPort with no peer is null audio: capture is silence as fast as
// real time passes, playback is consumed at the same rate.  Two ports
// joined with connect() are a loopback: what one plays the other hears,
// sample for sample, as the clock advances (an in-memory "air").  With a
// virtual clock, two TNCs then run faster than real time.
#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>

#include "ardop/audio/audio_port.hpp"

namespace ardop::audio {

class PacedAudioPort final : public AudioPort {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    explicit PacedAudioPort(Clock clock = {});

    /// Join two ports both ways (loopback).  Both must outlive each other's use.
    static void connect(PacedAudioPort& a, PacedAudioPort& b);

    std::size_t readCapture(std::span<std::int16_t> out) override;
    std::size_t writePlayback(std::span<const std::int16_t> samples) override;
    [[nodiscard]] std::size_t playbackPending() const override;
    bool start(std::string& error) override;
    void stop() override;
    void discardPlayback() override;
    [[nodiscard]] std::string captureDevices() const override { return peer_ ? "Loopback" : "Null"; }
    [[nodiscard]] std::string playbackDevices() const override { return peer_ ? "Loopback" : "Null"; }

    [[nodiscard]] bool running() const noexcept { return running_; }

private:
    /// Move the samples whose time has come: playback out to the peer
    /// (or nowhere), silence into capture when nothing is playing to us.
    void advance() const;
    [[nodiscard]] std::uint64_t samplesDue() const;

    Clock clock_;
    PacedAudioPort* peer_ = nullptr;
    bool running_ = false;
    std::chrono::steady_clock::time_point start_{};
    mutable std::uint64_t emitted_ = 0;           // playback samples moved on the clock
    mutable std::deque<std::int16_t> playback_;   // still to be played
    mutable std::deque<std::int16_t> heard_;      // captured, not yet read
};

}  // namespace ardop::audio
