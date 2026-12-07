// WAV files: 16-bit PCM in and out, for recording what the TNC hears and
// sends (ardop-tnc --write-wav) and decoding recordings offline
// (ardop-decode), as ardopcf's -w/-T/-d do.
#pragma once

#include <cstdint>
#include <expected>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace ardop::audio {

struct Wav {
    int sampleRate = 0;
    int channels = 0;
    std::vector<std::int16_t> samples;  // the first channel
};

/// A 16-bit PCM WAV, any rate; of several channels, the first.
[[nodiscard]] std::expected<Wav, std::string> readWav(const std::string& path);

/// `samples` at `rate`, converted to 12 kHz when the rate differs.
[[nodiscard]] std::vector<std::int16_t> to12k(const std::vector<std::int16_t>& samples, int rate);

/// A mono 16-bit WAV written as samples arrive; the header's sizes are
/// filled in on close (or destruction).
class WavWriter {
public:
    WavWriter() = default;
    ~WavWriter() { close(); }
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    bool open(const std::string& path, int sampleRate, std::string& error);
    void write(std::span<const std::int16_t> samples);
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return file_.is_open(); }

private:
    std::ofstream file_;
    std::uint32_t dataBytes_ = 0;
};

/// One whole mono 16-bit WAV.
bool writeWav(const std::string& path, int sampleRate, std::span<const std::int16_t> samples, std::string& error);

}  // namespace ardop::audio
