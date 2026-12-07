// The boundary between the modem and sound I/O.
//
// The modem always works at 12 kHz mono, as ARDOP_Win does.  A port owns
// the device (or file, or in-memory loopback) and any conversion to and
// from the device rate.
//
// Real-time rules for implementations: the device callback never
// allocates, locks, logs or calls into the modem.  It only moves samples
// through preallocated lock-free single-producer/single-consumer rings;
// the modem's worker thread drains capture and fills playback.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ardop::audio {

/// Modem sample rate (ARDOP_Win DemodulateDecode12K / EncodeModulate).
inline constexpr int kModemSampleRate = 12'000;

class AudioPort {
public:
    virtual ~AudioPort() = default;

    /// Copies up to `out.size()` captured 12 kHz samples into `out`;
    /// returns how many were copied.  Never blocks.
    virtual std::size_t readCapture(std::span<std::int16_t> out) = 0;

    /// Queues 12 kHz samples for playback; returns how many were accepted.
    /// Never blocks.
    virtual std::size_t writePlayback(std::span<const std::int16_t> samples) = 0;

    /// Samples queued for playback and not yet played.
    [[nodiscard]] virtual std::size_t playbackPending() const = 0;

    /// Open the devices and start moving samples (Main.StartCodec).  False
    /// with `error` set if they cannot be opened.
    virtual bool start(std::string& /*error*/) { return true; }
    /// Stop and close the devices (Main.StopCodec).
    virtual void stop() {}
    /// Drop what is queued for playback (AbortSoundStream).
    virtual void discardPlayback() {}
    /// MCB.CaptureDevice / PlaybackDevice: the devices the next start()
    /// opens (empty: the system default).
    virtual void selectDevices(std::string_view /*capture*/, std::string_view /*playback*/) {}
    /// The device stopped by itself (unplugged, or the system took it):
    /// the TNC restarts the codec, as ARDOP_Win's playback-failure path does.
    [[nodiscard]] virtual bool failed() const { return false; }
    /// CAPTUREDEVICES / PLAYBACKDEVICES: device names, comma separated.
    [[nodiscard]] virtual std::string captureDevices() const { return {}; }
    [[nodiscard]] virtual std::string playbackDevices() const { return {}; }
};

}  // namespace ardop::audio
