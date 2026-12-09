// ardop-tnc - headless ARDOP TNC: the ARDOP_Win 1.0.2.9 protocol behind
// its TCP host interface.

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <print>
#include <string_view>
#include <vector>

#include "ardop/audio/device_port.hpp"
#include "ardop/audio/paced_port.hpp"
#include "ardop/core/version.hpp"
#include "engine.hpp"
#include "options.hpp"

namespace {

std::atomic<bool> stopRequested{false};

extern "C" void onSignal(int) { stopRequested = true; }

std::string timestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    char buf[32];
    std::strftime(buf, sizeof buf, "%H:%M:%S", &tm);
    return std::string(buf) + "." + std::to_string(1000 + ms).substr(1);
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string_view> args(argv + 1, argv + argc);
    std::string error;
    const auto cl = ardop::tnc::parseCommandLine(args, error);
    if (!cl) {
        std::println(stderr, "ardop-tnc: {}", error);
        std::print(stderr, "{}", ardop::tnc::usage());
        return 2;
    }
    if (cl->showHelp) {
        std::print("{}", ardop::tnc::usage());
        return 0;
    }
    if (cl->showVersion) {
        std::println("{}", ardop::versionDescription());
        return 0;
    }
    if (cl->listDevices) {
        ardop::audio::DevicePort devices({.backend = cl->audioBackend});
        std::println("Capture devices:");
        for (const auto& name : devices.captureNames()) std::println("  {}", name);
        std::println("Playback devices:");
        for (const auto& name : devices.playbackNames()) std::println("  {}", name);
        if (const auto backend = devices.backendName(); !backend.empty()) std::println("(via {})", backend);
        if (const auto why = devices.backendError(); !why.empty()) {
            std::println(stderr, "ardop-tnc: {}", why);
            return 1;
        }
        return 0;
    }

    std::ofstream logFile;
    if (!cl->logPath.empty()) {
        logFile.open(cl->logPath, std::ios::app);
        if (!logFile) {
            std::println(stderr, "ardop-tnc: cannot write {}", cl->logPath);
            return 2;
        }
    }
    const auto log = [&](std::string_view text) {
        const auto line = timestamp() + " " + std::string(text);
        if (logFile.is_open()) {
            logFile << line << '\n';
            logFile.flush();
        } else {
            std::println(stderr, "{}", line);
        }
    };

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    ardop::audio::PacedAudioPort nullAudio;
    ardop::audio::DevicePort soundCard({.backend = cl->audioBackend});
    ardop::audio::AudioPort& audio = cl->nullAudio ? static_cast<ardop::audio::AudioPort&>(nullAudio) : soundCard;
    // LogStats' ARDOP_WinTNC_ARQSession_<date>.log beside the --log file
    // (none without --log).
    auto options = cl->engine;
    if (!cl->logPath.empty()) options.sessionLogDir = std::filesystem::absolute(cl->logPath).parent_path().string();
    ardop::tnc::Engine engine(std::move(options), audio, {}, log);
    engine.setCodecStartedHook([&] {
        if (cl->nullAudio) {
            log("Codec started: null audio");
            return;
        }
        log("Codec started (" + soundCard.backendName() + "): capture \"" + soundCard.openCaptureName() + "\" at " +
            std::to_string(soundCard.captureRate()) + " Hz, playback \"" + soundCard.openPlaybackName() + "\" at " +
            std::to_string(soundCard.playbackRate()) + " Hz");
    });
    log(std::string(ardop::versionDescription()));
    if (!engine.start(error)) {
        log("Cannot open the host interface: " + error);
        return 1;
    }
    while (engine.running() && !stopRequested) engine.service(std::chrono::milliseconds(20));
    engine.shutdown();
    log("Closed");
    return 0;
}
