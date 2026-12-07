// ardop-channel: put a 12 kHz 16-bit mono WAV through the channel simulator.
//
//   ardop-channel <in.wav> <out.wav> [--snr DB] [--offset HZ] [--ppm PPM]
//                 [--fading good|moderate|poor|flutter] [--seed N]
//   ardop-channel <in.wav> <out.wav> --upstream-noise DB --rnd-seed S
//
// The first form is the full chain (channel.hpp apply).  The second adds
// only ARDOP_Win's pink noise with VB Rnd reseeded by Rnd(-S), exactly as
// ardopwin-harness generate-noisy does.

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/channel/channel.hpp"

namespace {

std::optional<std::vector<std::int32_t>> readWav(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const std::vector<unsigned char> b{std::istreambuf_iterator<char>(file), {}};
    auto u16 = [&](std::size_t at) { return static_cast<std::uint32_t>(b[at] | (b[at + 1] << 8)); };
    auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };
    if (b.size() < 12 || std::string_view(reinterpret_cast<const char*>(b.data()), 4) != "RIFF") return std::nullopt;
    std::size_t offset = 12;
    bool format = false;
    while (offset + 8 <= b.size()) {
        const std::string_view id(reinterpret_cast<const char*>(b.data() + offset), 4);
        const std::size_t size = u32(offset + 4);
        const std::size_t body = offset + 8;
        if (id == "fmt ") {
            if (u16(body) != 1 || u16(body + 2) != 1 || u32(body + 4) != 12000 || u16(body + 14) != 16)
                return std::nullopt;
            format = true;
        } else if (id == "data" && format) {
            std::vector<std::int32_t> samples;
            for (std::size_t at = body; at + 1 < std::min(body + size, b.size()); at += 2)
                samples.push_back(static_cast<std::int16_t>(u16(at)));
            return samples;
        }
        offset = body + size + (size & 1);
    }
    return std::nullopt;
}

bool writeWav(const char* path, const std::vector<std::int32_t>& samples) {
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    auto put16 = [&](std::uint32_t v) {
        file.put(static_cast<char>(v & 0xFF));
        file.put(static_cast<char>((v >> 8) & 0xFF));
    };
    auto put32 = [&](std::uint32_t v) {
        put16(v & 0xFFFF);
        put16(v >> 16);
    };
    const auto dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    file.write("RIFF", 4);
    put32(36 + dataBytes);
    file.write("WAVEfmt ", 8);
    put32(16);
    put16(1);
    put16(1);
    put32(12000);
    put32(24000);
    put16(2);
    put16(16);
    file.write("data", 4);
    put32(dataBytes);
    for (const std::int32_t s : samples) {
        const std::int32_t c = s > 32767 ? 32767 : (s < -32768 ? -32768 : s);
        put16(static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(c))));
    }
    return static_cast<bool>(file);
}

int usage() {
    std::fputs(
        "usage: ardop-channel <in.wav> <out.wav> [--snr DB] [--offset HZ] [--ppm PPM]\n"
        "                     [--fading good|moderate|poor|flutter] [--seed N]\n"
        "       ardop-channel <in.wav> <out.wav> --upstream-noise DB --rnd-seed S\n",
        stderr);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    ardop::channel::ChannelSettings settings;
    std::optional<int> upstreamSn;
    float rndSeed = 1;
    try {
        for (int i = 3; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (i + 1 >= argc) return usage();
            const std::string value = argv[++i];
            if (arg == "--snr") settings.snDb = std::stoi(value);
            else if (arg == "--offset") settings.offsetHz = std::stod(value);
            else if (arg == "--ppm") settings.clockPpm = std::stod(value);
            else if (arg == "--seed") settings.seed = std::stoull(value);
            else if (arg == "--upstream-noise") upstreamSn = std::stoi(value);
            else if (arg == "--rnd-seed") rndSeed = std::stof(value);
            else if (arg == "--fading") {
                settings.fading = ardop::channel::FadingProfile::named(value);
                if (!settings.fading) return usage();
            } else {
                return usage();
            }
        }
    } catch (const std::exception&) {
        return usage();
    }

    const auto in = readWav(argv[1]);
    if (!in) {
        std::fprintf(stderr, "ardop-channel: %s is not a 12 kHz 16-bit mono WAV\n", argv[1]);
        return 1;
    }
    const auto out = upstreamSn ? ardop::channel::addUpstreamNoise(*in, *upstreamSn, rndSeed)
                                : ardop::channel::apply(*in, settings);
    if (!writeWav(argv[2], out)) {
        std::fprintf(stderr, "ardop-channel: cannot write %s\n", argv[2]);
        return 1;
    }
    return 0;
}
