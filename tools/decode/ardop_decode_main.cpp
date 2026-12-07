// ardop-decode: what the receiver makes of a recording.  Each WAV (any
// rate, first channel) goes through core::FrameReceiver as captured audio;
// every leader, frame type and decode is printed with its time in the file.
//
//   ardop-decode [--session CALLER TARGET] [--iss] [--refine600] file.wav...
//
// Frames inside an ARQ session are sent under its session ID, so their
// types are only found with --session (the two callsigns of the ARQCALL,
// caller first).  --iss restricts the types to those an ISS (or an IDLE
// station) receives, as the protocol does in those states.

#include <chrono>
#include <cstdio>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/audio/wav.hpp"
#include "ardop/core/crc.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/frame_receiver.hpp"
#include "ardop/core/modulator.hpp"

namespace {

using namespace ardop;

struct Printer final : core::FrameReceiver::Listener {
    core::FrameTypeContext types;
    core::DecodeContext decode;
    const core::FrameReceiver* receiver = nullptr;
    double seconds = 0;  // end of the block being processed
    int frames = 0, decoded = 0;

    core::FrameTypeContext frameTypeContext() override { return types; }
    core::DecodeContext decodeContext() override { return decode; }
    void leaderDetected(double offsetHz, int snDb) override {
        std::println("{:9.3f}  leader      offset {:+.1f} Hz, S:N {} dB", seconds, offsetHz, snDb);
    }
    void frameSyncTimeout() override { std::println("{:9.3f}  no frame sync", seconds); }
    void frameTypeDetected(int frameType) override {
        if (frameType < 0)
            std::println("{:9.3f}  frame type  none close enough", seconds);
        else
            std::println("{:9.3f}  frame type  {} (0x{:02X})", seconds,
                         core::frameName(static_cast<std::uint8_t>(frameType)), frameType);
    }
    void frameReceived(int frameType, const core::DecodedFrame& f) override {
        ++frames;
        if (f.ok) ++decoded;
        std::string detail;
        if (!f.caller.empty()) detail += " " + f.caller + ">" + f.target;
        if (!f.callId.empty()) detail += " " + f.callId + " " + f.gridSquare;
        if (f.timingMs >= 0) detail += " timing " + std::to_string(f.timingMs) + " ms";
        if (!f.data.empty()) detail += " " + std::to_string(f.data.size()) + " bytes";
        std::println("{:9.3f}  {:<11} {} {}{}  Q={}", seconds, f.ok ? "decoded" : "FAILED",
                     core::frameName(static_cast<std::uint8_t>(frameType)), f.ok ? "PASS" : "FAIL", detail,
                     receiver->demodulator().lastReceivedFrameQuality());
    }
};

int usage() {
    std::print(stderr,
               "usage: ardop-decode [--session CALLER TARGET] [--iss] [--refine600] file.wav...\n"
               "  --session  decode frames of the ARQ session between these calls\n"
               "  --iss      only the frame types an ISS or IDLE station receives\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string_view> args(argv + 1, argv + argc);
    core::FrameTypeContext types;
    core::ReceiveSettings settings;
    std::vector<std::string> files;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--session" && i + 2 < args.size()) {
            types.connected = true;
            types.sessionId = core::generateSessionId(args[i + 1], args[i + 2]);
            std::println("session {}>{}: ID 0x{:02X}", args[i + 1], args[i + 2], types.sessionId);
            i += 2;
        } else if (args[i] == "--iss") {
            types.issOrIdle = true;
        } else if (args[i] == "--refine600") {
            settings.refine600BaudTiming = true;
        } else if (args[i].starts_with("-")) {
            return usage();
        } else {
            files.emplace_back(args[i]);
        }
    }
    if (files.empty()) return usage();

    const core::Modulator modulator;
    int failures = 0;
    for (const auto& path : files) {
        const auto wav = audio::readWav(path);
        if (!wav) {
            std::println(stderr, "ardop-decode: {}", wav.error());
            ++failures;
            continue;
        }
        std::println("{}: {} Hz, {} channel(s), {:.2f} s", path, wav->sampleRate, wav->channels,
                     static_cast<double>(wav->samples.size()) / wav->sampleRate);
        auto samples = audio::to12k(wav->samples, wav->sampleRate);
        samples.resize(samples.size() + 12000, 0);  // a second of silence to finish the last frame
        // Time is the file's own: the demodulator's 20 s windows follow it.
        std::size_t position = 0;
        const auto clock = [&] {
            return std::chrono::steady_clock::time_point{} + std::chrono::hours(1) +
                   std::chrono::microseconds(static_cast<long long>(position) * 1000000 / 12000);
        };
        core::FrameReceiver receiver(core::Demodulator(modulator.leaderTemplate(), settings, clock));
        Printer printer;
        printer.types = types;
        printer.receiver = &receiver;
        for (; position < samples.size(); position += 1024) {
            const auto n = std::min<std::size_t>(1024, samples.size() - position);
            printer.seconds = static_cast<double>(position + n) / 12000.0;
            receiver.process(std::span(samples).subspan(position, n), printer);
        }
        std::println("{}: {} frame(s), {} decoded", path, printer.frames, printer.decoded);
    }
    return failures ? 1 : 0;
}
