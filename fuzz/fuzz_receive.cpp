// The whole receive path on audio: 12 kHz 16-bit samples into a listening
// ARQ station (Modem::capture: leader search, frame sync and type, the 4FSK,
// 600 baud, PSK and 16QAM demodulators with memory ARQ, Reed-Solomon, the
// protocol's answers) with MainPoll running as time passes, and the busy
// detector between frames.
//
// Input: little-endian samples (a WAV's 44-byte header just decodes as a
// short burst of noise).  The seed corpus is the conformance vectors'
// WAVs (tests/vectors/ardop_win and ardop_win_noisy), so mutation starts
// from frames the receiver locks onto.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace std::chrono_literals;
    ardop::fuzz::Station station(ardop::protocol::ProtocolMode::arq, "K1ABC");
    station.modem.setListen(true);

    std::vector<std::int16_t> samples(size / 2);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(data[2 * i] | (data[2 * i + 1] << 8)));

    // Upstream's capture blocks: 1024 samples, about 85 ms at 12 kHz.
    constexpr std::size_t kBlock = 1024;
    for (std::size_t at = 0; at < samples.size(); at += kBlock) {
        const auto n = std::min(kBlock, samples.size() - at);
        station.modem.capture(std::span<const std::int16_t>(samples).subspan(at, n));
        station.advance(85ms);
    }
    // Silence after it, so a frame at the very end is completed or dropped.
    const std::vector<std::int16_t> silence(kBlock, 0);
    for (int i = 0; i < 24; ++i) {
        station.modem.capture(silence);
        station.advance(85ms);
    }
    return 0;
}
