// Minimal reader for the test-vector WAV format (12 kHz, 16-bit, mono PCM).
#pragma once

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace ardop::test {

struct WavData {
    int sampleRate = 0;
    int channels = 0;
    int bitsPerSample = 0;
    std::vector<std::int16_t> samples;
};

inline std::expected<WavData, std::string> readWav(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::unexpected("cannot open " + path.string());
    const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};

    auto u16 = [&](std::size_t at) { return static_cast<std::uint32_t>(bytes[at] | (bytes[at + 1] << 8)); };
    auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };

    if (bytes.size() < 12 || std::string(bytes.begin(), bytes.begin() + 4) != "RIFF" ||
        std::string(bytes.begin() + 8, bytes.begin() + 12) != "WAVE")
        return std::unexpected("not a RIFF/WAVE file");

    WavData wav;
    bool haveFormat = false;
    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const std::string id(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                             bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4));
        const std::size_t size = u32(offset + 4);
        const std::size_t body = offset + 8;
        if (body + size > bytes.size() && id != "data") return std::unexpected("truncated chunk " + id);
        if (id == "fmt ") {
            if (u16(body) != 1) return std::unexpected("not PCM");
            wav.channels = static_cast<int>(u16(body + 2));
            wav.sampleRate = static_cast<int>(u32(body + 4));
            wav.bitsPerSample = static_cast<int>(u16(body + 14));
            haveFormat = true;
        } else if (id == "data") {
            if (!haveFormat) return std::unexpected("data before fmt");
            const std::size_t end = std::min(body + size, bytes.size());
            for (std::size_t at = body; at + 1 < end; at += 2)
                wav.samples.push_back(static_cast<std::int16_t>(u16(at)));
            return wav;
        }
        offset = body + size + (size & 1);
    }
    return std::unexpected("no data chunk");
}

}  // namespace ardop::test
