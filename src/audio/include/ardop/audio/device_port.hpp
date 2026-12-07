// The sound card: an AudioPort on miniaudio (plan 05 item 4).
//
// ARDOP_Win's StartCodec/StopCodec and device lists, on whatever the
// platform offers (WASAPI/DirectSound/WinMM, CoreAudio, PulseAudio/ALSA/
// JACK).  Capture and playback are separate devices, opened mono at their
// native rate; the Resampler converts to and from 12 kHz on the TNC's
// thread.  The device callbacks only move samples through SpscRings.
//
// Device names: miniaudio's (the system's friendly names).  Duplicates get
// "-2", "-3" as EnumerateCaptureDevices adds them.  A selection matches the
// text in parentheses, as InParen does ("CAPTURE USB AUDIO CODEC" selects
// "Microphone (USB Audio CODEC)"), but without regard to case; an empty
// selection is the system's default device.
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/audio/audio_port.hpp"

namespace ardop::audio {

class DevicePort final : public AudioPort {
public:
    struct Options {
        /// Only miniaudio's null backend (a simulated device: tests).
        bool nullBackend = false;
        /// One miniaudio backend by name ("alsa", "pulseaudio", "jack",
        /// "coreaudio", "wasapi", ...); empty: the first that works, in
        /// miniaudio's order (on Linux PulseAudio/PipeWire before ALSA).
        std::string backend;
        /// Device period (callback size), ms.
        int periodMs = 20;
    };

    DevicePort();
    explicit DevicePort(Options options);
    ~DevicePort() override;
    DevicePort(const DevicePort&) = delete;
    DevicePort& operator=(const DevicePort&) = delete;

    std::size_t readCapture(std::span<std::int16_t> out) override;
    std::size_t writePlayback(std::span<const std::int16_t> samples) override;
    [[nodiscard]] std::size_t playbackPending() const override;
    bool start(std::string& error) override;
    void stop() override;
    void discardPlayback() override;
    void selectDevices(std::string_view capture, std::string_view playback) override;
    [[nodiscard]] bool failed() const override;
    [[nodiscard]] std::string captureDevices() const override;
    [[nodiscard]] std::string playbackDevices() const override;

    /// The names as enumerated (with "-n" for duplicates), in system order.
    [[nodiscard]] std::vector<std::string> captureNames() const;
    [[nodiscard]] std::vector<std::string> playbackNames() const;
    /// The devices and rates now open (empty before start()).
    [[nodiscard]] std::string openCaptureName() const;
    [[nodiscard]] std::string openPlaybackName() const;
    [[nodiscard]] int captureRate() const;
    [[nodiscard]] int playbackRate() const;
    /// Which backend miniaudio chose ("WASAPI", "Core Audio", ...).
    [[nodiscard]] std::string backendName() const;
    /// Why there is no backend (empty when there is one).
    [[nodiscard]] std::string backendError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// InParen: the text inside the outermost parentheses, trimmed, or the
/// whole string trimmed.
[[nodiscard]] std::string inParen(std::string_view s);
/// Does `selection` (a host's CAPTURE/PLAYBACK value) name `device`?
[[nodiscard]] bool deviceMatches(std::string_view selection, std::string_view device);
/// EnumerateCaptureDevices' "-n" tags for repeated names.
[[nodiscard]] std::vector<std::string> tagDuplicates(std::vector<std::string> names);

}  // namespace ardop::audio
