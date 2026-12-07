// The audio module: the 12 kHz resampler, the SPSC ring, device naming as
// ARDOP_Win's StartCodec matches it, and the miniaudio port on miniaudio's
// null backend (a simulated device, so this runs anywhere).

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

#include "ardop/audio/device_port.hpp"
#include "ardop/audio/resampler.hpp"
#include "ardop/audio/spsc_ring.hpp"
#include "ardop/audio/wav.hpp"

using namespace ardop::audio;

namespace {

std::vector<float> tone(double hz, int rate, int count, double amplitude = 0.5) {
    std::vector<float> v(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        v[static_cast<std::size_t>(i)] =
            static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * i / static_cast<double>(rate)));
    return v;
}

// Error of the resampled tone against the ideal one (delayed by the
// filter), in dB relative to the tone, over the settled middle.
double toneErrorDb(int inRate, int outRate, double hz) {
    Resampler r(inRate, outRate);
    std::vector<float> out;
    r.process(tone(hz, inRate, inRate), out);
    const double delay = r.delay();
    double err = 0, sig = 0;
    const auto settle = static_cast<std::size_t>(std::ceil(2 * delay)) + 10;
    for (std::size_t m = settle; m + settle < out.size(); ++m) {
        const double ideal = 0.5 * std::sin(2 * std::numbers::pi * hz * (static_cast<double>(m) - delay) / outRate);
        err += (static_cast<double>(out[m]) - ideal) * (static_cast<double>(out[m]) - ideal);
        sig += ideal * ideal;
    }
    return 10 * std::log10(err / sig);
}

double rmsDb(const std::vector<float>& v, std::size_t from, double reference) {
    double sum = 0;
    for (std::size_t i = from; i < v.size(); ++i) sum += static_cast<double>(v[i]) * static_cast<double>(v[i]);
    return 10 * std::log10(sum / static_cast<double>(v.size() - from) / (reference * reference / 2));
}

}  // namespace

TEST_CASE("Audio: the resampler passes ARDOP's band unchanged at the usual device rates") {
    for (const int rate : {48000, 44100, 96000, 16000}) {
        CAPTURE(rate);
        for (const double hz : {300.0, 1500.0, 2750.0, 3900.0}) {
            CAPTURE(hz);
            CHECK(toneErrorDb(rate, 12000, hz) < -60);  // capture: device -> 12 kHz
            CHECK(toneErrorDb(12000, rate, hz) < -60);  // playback: 12 kHz -> device
        }
    }
}

TEST_CASE("Audio: what would alias into 12 kHz is removed") {
    for (const int rate : {48000, 44100}) {
        CAPTURE(rate);
        for (const double hz : {6500.0, 9000.0, 10500.0, 15000.0}) {
            CAPTURE(hz);
            Resampler r(rate, 12000);
            std::vector<float> out;
            r.process(tone(hz, rate, rate), out);
            CHECK(rmsDb(out, 500, 0.5) < -75);
        }
    }
    // Playback: no image of a 2 kHz tone near 10 or 14 kHz.
    Resampler up(12000, 48000);
    std::vector<float> out;
    up.process(tone(2000, 12000, 12000), out);
    double image = 0, total = 0;  // correlate with 10 kHz (image of 2 kHz about 12 kHz)
    double re = 0, im = 0;
    for (std::size_t i = 1000; i < out.size(); ++i) {
        const double ph = 2 * std::numbers::pi * 10000.0 * static_cast<double>(i) / 48000.0;
        const auto v = static_cast<double>(out[i]);
        re += v * std::cos(ph);
        im += v * std::sin(ph);
        total += v * v;
    }
    image = (re * re + im * im) * 2 / static_cast<double>(out.size() - 1000);
    CHECK(10 * std::log10(image / total) < -75);
}

TEST_CASE("Audio: the resampler streams: any block sizes give the same samples") {
    for (const auto& [in, outRate] : {std::pair{48000, 12000}, std::pair{44100, 12000}, std::pair{12000, 44100}}) {
        CAPTURE(in);
        const auto x = tone(1234, in, in / 2);
        Resampler whole(in, outRate), parts(in, outRate);
        std::vector<float> a, b;
        whole.process(x, a);
        std::size_t pos = 0, step = 1;
        while (pos < x.size()) {
            const auto n = std::min(step, x.size() - pos);
            parts.process(std::span(x).subspan(pos, n), b);
            pos += n;
            step = step * 7 % 1013 + 1;
        }
        CHECK(a == b);
        // Output length is in proportion to the input.
        CHECK(std::abs(static_cast<double>(a.size()) - static_cast<double>(x.size()) * outRate / in) <= 1.0);
    }
}

TEST_CASE("Audio: int16 conversion clamps and rounds") {
    CHECK(toInt16(0.0) == 0);
    CHECK(toInt16(1.0) == 32767);
    CHECK(toInt16(-1.5) == -32768);
    CHECK(toInt16(0.4 / 32768) == 0);
    CHECK(toInt16(0.6 / 32768) == 1);
    CHECK(toFloat(-32768) == -1.0f);
}

TEST_CASE("Audio: the SPSC ring wraps, and never takes more than it holds") {
    SpscRing<int> ring(5);
    CHECK(ring.capacity() == 8);
    std::vector<int> in(6), out(8);
    for (int round = 0; round < 10; ++round) {
        for (int i = 0; i < 6; ++i) in[static_cast<std::size_t>(i)] = round * 10 + i;
        CHECK(ring.push(in) == 6);
        CHECK(ring.push(in) == 2);  // only two more fit
        CHECK(ring.size() == 8);
        CHECK(ring.pop(std::span(out).first(6)) == 6);
        CHECK(out[0] == round * 10);
        CHECK(out[5] == round * 10 + 5);
        CHECK(ring.pop(out) == 2);
        CHECK(out[0] == round * 10);  // the two extra were the first two again
        CHECK(ring.size() == 0);
    }
}

TEST_CASE("Audio: device names as ARDOP_Win's StartCodec matches them") {
    CHECK(inParen("Microphone (USB Audio CODEC)") == "USB Audio CODEC");
    CHECK(inParen("Line In (2- (USB) Audio) ") == "2- (USB) Audio");  // outermost: first '(' to last ')'
    CHECK(inParen("  Built-in Microphone ") == "Built-in Microphone");
    CHECK(inParen("odd ()") == "odd ()");
    CHECK(deviceMatches("USB AUDIO CODEC", "Microphone (USB Audio CODEC)"));
    CHECK(deviceMatches("MICROPHONE (USB AUDIO CODEC)", "Microphone (USB Audio CODEC)"));
    CHECK(deviceMatches("microphone (usb audio codec)-2", "Microphone (USB Audio CODEC)-2"));
    CHECK_FALSE(deviceMatches("USB AUDIO CODEC", "Speakers (Realtek Audio)"));
    CHECK(tagDuplicates({"A", "B", "A", "A", "B"}) == std::vector<std::string>{"A", "B", "A-2", "A-3", "B-2"});
}

TEST_CASE("Audio: the sound card port on miniaudio's null device") {
    DevicePort port({.nullBackend = true, .backend = {}, .periodMs = 10});
    const auto captures = port.captureNames();
    const auto playbacks = port.playbackNames();
    REQUIRE_FALSE(captures.empty());
    REQUIRE_FALSE(playbacks.empty());
    CHECK(port.captureDevices().find(captures.front()) != std::string::npos);

    std::string error;
    port.selectDevices("no such device", "");
    CHECK_FALSE(port.start(error));
    CHECK(error.find("NO SUCH DEVICE") != std::string::npos);

    port.selectDevices(captures.front(), playbacks.front());
    REQUIRE_MESSAGE(port.start(error), error);
    CHECK(port.openCaptureName() == captures.front());
    CHECK(port.captureRate() > 0);
    CHECK(port.playbackRate() > 0);
    CHECK(port.backendName() == "Null");
    CHECK(port.playbackPending() == 0);

    // A 0.3 s transmission is pending until the device has played it out.
    std::vector<std::int16_t> burst(3600, 1000);
    CHECK(port.writePlayback(burst) == burst.size());
    CHECK(port.playbackPending() > 3000);
    std::vector<std::int16_t> buffer(1024);
    std::size_t captured = 0;
    const auto t0 = std::chrono::steady_clock::now();
    while (port.playbackPending() > 0 && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        while (const auto n = port.readCapture(buffer)) captured += n;
    }
    const auto took = std::chrono::steady_clock::now() - t0;
    CHECK(port.playbackPending() == 0);
    CHECK(took >= std::chrono::milliseconds(250));  // real time, give or take a period
    CHECK(took < std::chrono::milliseconds(2000));
    // Capture runs at 12 kHz meanwhile (the null device's own clock is loose).
    const double seconds = std::chrono::duration<double>(took).count();
    CHECK(static_cast<double>(captured) > 12000 * seconds * 0.5);
    CHECK(static_cast<double>(captured) < 12000 * seconds * 1.5 + 2048);
    CHECK_FALSE(port.failed());

    // Discarding stops a transmission at once.
    CHECK(port.writePlayback(burst) == burst.size());
    port.discardPlayback();
    for (int i = 0; i < 100 && port.playbackPending() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(port.playbackPending() == 0);

    port.stop();
    CHECK(port.openCaptureName().empty());
    CHECK_FALSE(port.failed());  // stopping on purpose is not a failure
    CHECK(port.readCapture(buffer) == 0);
}

TEST_CASE("Audio: a named backend, and one that does not exist") {
    DevicePort port({.backend = "no-such-backend"});
    CHECK(port.captureNames().empty());
    std::string error;
    CHECK_FALSE(port.start(error));
    CHECK(error.find("no-such-backend") != std::string::npos);
    DevicePort null({.backend = "null", .periodMs = 10});
    CHECK_FALSE(null.captureNames().empty());
    CHECK(null.backendName() == "Null");
}

TEST_CASE("Audio: WAV files written as they grow, read back at any rate") {
    const auto dir = std::filesystem::temp_directory_path() / "ardop-wav-test";
    std::filesystem::create_directories(dir);
    const auto path = (dir / "a.wav").string();
    std::string error;
    {
        WavWriter w;
        REQUIRE(w.open(path, 12000, error));
        const std::vector<std::int16_t> a{1, -2, 3}, b{32767, -32768};
        w.write(a);
        w.write(b);
    }  // the destructor fills in the sizes
    auto wav = readWav(path);
    REQUIRE_MESSAGE(wav, wav.error());
    CHECK(wav->sampleRate == 12000);
    CHECK(wav->channels == 1);
    CHECK(wav->samples == std::vector<std::int16_t>{1, -2, 3, 32767, -32768});
    CHECK(std::filesystem::file_size(path) == 44 + 10);

    // A 48 kHz stereo recording: the first channel, converted to 12 kHz.
    {
        std::ofstream f(dir / "s.wav", std::ios::binary);
        const auto put = [&](std::uint32_t v, int n) {
            for (int i = 0; i < n; ++i) f.put(static_cast<char>((v >> (8 * i)) & 0xFF));
        };
        const std::uint32_t frames = 4800;
        f.write("RIFF", 4);
        put(36 + frames * 4, 4);
        f.write("WAVEfmt ", 8);
        put(16, 4); put(1, 2); put(2, 2); put(48000, 4); put(48000 * 4, 4); put(4, 2); put(16, 2);
        f.write("data", 4);
        put(frames * 4, 4);
        const auto x = tone(1000, 48000, static_cast<int>(frames));
        for (std::uint32_t i = 0; i < frames; ++i) {
            put(static_cast<std::uint16_t>(toInt16(static_cast<double>(x[i]))), 2);
            put(0x7FFF, 2);  // the second channel is ignored
        }
    }
    wav = readWav((dir / "s.wav").string());
    REQUIRE_MESSAGE(wav, wav.error());
    CHECK(wav->channels == 2);
    CHECK(wav->samples.size() == 4800);
    const auto at12 = to12k(wav->samples, wav->sampleRate);
    CHECK(std::abs(static_cast<double>(at12.size()) - 1200.0) <= 1.0);
    CHECK_FALSE(readWav((dir / "missing.wav").string()));
    std::filesystem::remove_all(dir);
}
