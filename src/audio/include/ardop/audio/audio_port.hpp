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
};

}  // namespace ardop::audio
