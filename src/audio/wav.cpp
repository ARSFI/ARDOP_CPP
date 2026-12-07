#include "ardop/audio/wav.hpp"

#include <algorithm>
#include <iterator>

#include "ardop/audio/resampler.hpp"

namespace ardop::audio {

namespace {

void put16(std::ofstream& f, std::uint32_t v) {
    const char b[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
    f.write(b, 2);
}

void put32(std::ofstream& f, std::uint32_t v) {
    put16(f, v & 0xFFFF);
    put16(f, v >> 16);
}

void header(std::ofstream& f, int rate, std::uint32_t dataBytes) {
    f.write("RIFF", 4);
    put32(f, 36 + dataBytes);
    f.write("WAVEfmt ", 8);
    put32(f, 16);
    put16(f, 1);  // PCM
    put16(f, 1);  // mono
    put32(f, static_cast<std::uint32_t>(rate));
    put32(f, static_cast<std::uint32_t>(rate) * 2);
    put16(f, 2);   // block align
    put16(f, 16);  // bits
    f.write("data", 4);
    put32(f, dataBytes);
}

}  // namespace

std::expected<Wav, std::string> readWav(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::unexpected("cannot open " + path);
    const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto u16 = [&](std::size_t at) { return static_cast<std::uint32_t>(bytes[at] | (bytes[at + 1] << 8)); };
    const auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };
    if (bytes.size() < 12 || std::string(bytes.begin(), bytes.begin() + 4) != "RIFF" ||
        std::string(bytes.begin() + 8, bytes.begin() + 12) != "WAVE")
        return std::unexpected(path + ": not a RIFF/WAVE file");
    Wav wav;
    int bits = 0;
    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const std::string id(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                             bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4));
        const std::size_t size = u32(offset + 4);
        const std::size_t body = offset + 8;
        if (id == "fmt ") {
            if (body + 16 > bytes.size()) return std::unexpected(path + ": short fmt chunk");
            if (u16(body) != 1 && u16(body) != 0xFFFE) return std::unexpected(path + ": not PCM");
            wav.channels = static_cast<int>(u16(body + 2));
            wav.sampleRate = static_cast<int>(u32(body + 4));
            bits = static_cast<int>(u16(body + 14));
        } else if (id == "data") {
            if (wav.channels < 1 || bits != 16) return std::unexpected(path + ": not 16-bit PCM");
            // A recorder killed mid-file leaves the size unset: read to the end.
            const std::size_t end = size == 0 || body + size > bytes.size() ? bytes.size() : body + size;
            const auto frame = static_cast<std::size_t>(wav.channels) * 2;
            for (std::size_t at = body; at + frame <= end; at += frame)
                wav.samples.push_back(static_cast<std::int16_t>(u16(at)));
            return wav;
        }
        offset = body + size + (size & 1);
    }
    return std::unexpected(path + ": no data chunk");
}

std::vector<std::int16_t> to12k(const std::vector<std::int16_t>& samples, int rate) {
    if (rate == 12000) return samples;
    std::vector<float> in(samples.size()), out;
    std::ranges::transform(samples, in.begin(), toFloat);
    Resampler r(rate, 12000);
    r.process(in, out);
    std::vector<std::int16_t> result(out.size());
    std::ranges::transform(out, result.begin(), [](float v) { return toInt16(static_cast<double>(v)); });
    return result;
}

bool WavWriter::open(const std::string& path, int sampleRate, std::string& error) {
    close();
    file_.open(path, std::ios::binary | std::ios::trunc);
    if (!file_) {
        error = "cannot write " + path;
        return false;
    }
    dataBytes_ = 0;
    header(file_, sampleRate, 0);  // sizes filled in by close()
    return true;
}

void WavWriter::write(std::span<const std::int16_t> samples) {
    if (!file_.is_open()) return;
    for (const auto s : samples) put16(file_, static_cast<std::uint16_t>(s));
    dataBytes_ += static_cast<std::uint32_t>(samples.size() * 2);
}

void WavWriter::close() {
    if (!file_.is_open()) return;
    file_.seekp(4);
    put32(file_, 36 + dataBytes_);
    file_.seekp(40);
    put32(file_, dataBytes_);
    file_.close();
}

bool writeWav(const std::string& path, int sampleRate, std::span<const std::int16_t> samples, std::string& error) {
    WavWriter w;
    if (!w.open(path, sampleRate, error)) return false;
    w.write(samples);
    w.close();
    return true;
}

}  // namespace ardop::audio
