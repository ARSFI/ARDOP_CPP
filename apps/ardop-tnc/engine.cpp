#include "engine.hpp"

#include "radio_setup.hpp"
#include "session_log.hpp"
#include "setup.hpp"

#include <algorithm>
#include <cctype>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>

#include "ardop/core/version.hpp"

namespace ardop::tnc {

using namespace std::chrono_literals;

namespace {

/// Main: objPlayback.Volume = Min(-5000 + 50 * DriveLevel, 0), DirectSound
/// hundredths of a dB: 90 is -5 dB, 100 full scale.
double driveGain(int driveLevel) {
    const int hundredthsDb = std::min(-5000 + 50 * driveLevel, 0);
    return std::pow(10.0, hundredthsDb / 2000.0);
}

}  // namespace

void useClassicNumericLocale() { std::setlocale(LC_NUMERIC, "C"); }

Engine::Engine(EngineOptions options, audio::AudioPort& audio, Clock clock, LogSink logSink)
    : options_(std::move(options)),
      audio_(audio),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })),
      log_(std::move(logSink)),
      debugLog_(options_.debugLogDir, "ARDOP_CPP " + std::string(kVersion)),
      radio_(options_.serialOpener, [this](std::string_view text) { log(text); }),
      server_(options_.tcp, *this),
      link_(server_),
      playback_(*this),
      modem_(options_.settings, link_, playback_, clock_),
      processor_(modem_, link_, *this, options_.hostSettings),
      captureBuffer_(1024) {
    link_.setTrace([this](std::string_view text) {
        if (options_.hostSettings.commandTrace) log("Command Trace " + std::string(text));
    });
    if (!options_.debugLogDir.empty()) {
        using Gate = protocol::Modem::DebugGate;
        modem_.setDebugLog(
            [this](Gate gate) {
                return gate == Gate::commandTrace ? options_.hostSettings.commandTrace : options_.hostSettings.debugLog;
            },
            [this](std::string_view text) { debugLog_.write(text, std::chrono::system_clock::now()); });
    }
    if (!options_.sessionLogDir.empty()) {
        modem_.setSessionStatsSink([dir = options_.sessionLogDir](const protocol::SessionStats& block) {
            appendSessionStats(dir, block, std::chrono::system_clock::now(), kVersion);
        });
    }
}

bool Engine::start(std::string& error) {
    debug("");  // Main_Load: the "[<product> <version>]" line that starts a run
    if (!server_.listen(error)) return false;
    log("Host interface on " + options_.tcp.address + " ports " + std::to_string(server_.commandPort()) + "," +
        std::to_string(server_.dataPort()));
    const auto now = clock_();
    nextPoll_ = now + protocol::Modem::kPollInterval;
    if (options_.codecStartDelay.count() >= 0) codecStartAt_ = now + options_.codecStartDelay;
    // Main_Load: with radio control on, a Radio and InitRadioPorts.
    if (modem_.settings().radioControl && !options_.hostSettings.radio.present) {
        options_.hostSettings.radio.present = true;
        std::string fault;
        initRadioPorts(fault);
    }
    return true;
}

Setup Engine::setup(const IniFile& ini) const {
    return loadSetup(modem_.settings(), options_.hostSettings, options_.tcp, ini);
}

void Engine::applySetup(const Setup& before, const Setup& after, std::uint16_t tcpPort) {
    tnc::applySetup(after, tcpPort, modem_.settings(), options_.hostSettings, options_.tcp);
    restartAfterSetup(devicesChanged(before, after));
    options_.hostSettings.radio.menu = modem_.settings().radioControl;  // RadioMenu.Enabled
    if (modem_.settings().radioControl && !options_.hostSettings.radio.present) {
        options_.hostSettings.radio.present = true;
        std::string fault;
        initRadioPorts(fault);
    }
}

void Engine::setupCancelled() { restartAfterSetup(false); }

RadioSetup Engine::radioSetup() const { return loadRadioSetup(modem_.settings(), options_.hostSettings); }

void Engine::applyRadioSetup(const RadioSetup& setup) {
    tnc::applyRadioSetup(setup, modem_.settings(), options_.hostSettings);
    if (!setup.radioControl) return;  // DialogResult is not OK
    // objRadio.CloseRadio, objRadio = Nothing; then, radio control being
    // on, a new Radio and InitRadioPorts.
    radio_.close();
    options_.hostSettings.radio.present = true;
    std::string fault;
    initRadioPorts(fault);  // a port that will not open is logged there
}

void Engine::restartAfterSetup(bool devicesChanged) {
    // BasicSetupToolStripMenuItem_Click: DialogResult.OK, or more than 5 s
    // since the last sound card sample.
    if (!devicesChanged && clock_() - lastCapture_ <= std::chrono::seconds(5)) return;
    if (options_.hostSettings.debugLog) {
        log("[BasicSetupDialog] Restarting Codecs");
        debug("[BasicSetupDialog] Restarting Codecs");
    }
    std::string fault;
    if (stopCodec(fault)) {
        fault.clear();
        if (!startCodec(fault)) log("[BasicSetupDialog] Failure to restart Codec after setup change. Fault: " + fault);
    } else {
        log("[BasicSetupDialog] Failure to stop Codec after setup change. Fault: " + fault);
    }
}

void Engine::shutdown() {
    debug("Closing");  // Main_FormClosing
    server_.close();
    std::string fault;
    if (codecRunning_) stopCodec(fault);
    radio_.close();  // Main_FormClosing: objRadio.CloseRadio
    debugLog_.close();
    running_ = false;
}

void Engine::service(std::chrono::milliseconds wait) {
    auto now = clock_();
    // Wake for the next MainPoll tick at the latest.
    if (nextPoll_ > now)
        wait = std::min(wait, std::chrono::ceil<std::chrono::milliseconds>(nextPoll_ - now));
    else
        wait = 0ms;
    server_.poll(wait);
    if (!running_) return;
    now = clock_();
    radio_.poll(now);  // tmrPTTWatchdog

    // tmrStartCODEC (a failed start is tried again in 2 s, as upstream's
    // restart path does).
    if (codecStartAt_ && now >= *codecStartAt_) {
        codecStartAt_.reset();
        std::string fault;
        if (!startCodec(fault)) codecStartAt_ = now + 2s;
    }

    if (codecRunning_) {
        // ProcessCapturedData, a block at a time.
        for (;;) {
            const auto n = audio_.readCapture(captureBuffer_);
            if (n == 0) break;
            lastCapture_ = now;
            rxWav_.write(std::span<const std::int16_t>(captureBuffer_).first(n));
            modem_.capture(std::span<const std::int16_t>(captureBuffer_).first(n));
            if (n < captureBuffer_.size()) break;
        }
        if (playback_.pump()) modem_.playbackFinished();
        // The device stopped by itself (HandlePendingPlaybackDeviceFailure),
        // or MainPoll's "> 10 seconds with no sound card samples".  Also
        // (not upstream; review 2026-12-07 I2) a frame still playing 2 s
        // past its length: a playback device that stopped taking samples
        // without saying so would otherwise keep PTT on, and the modem
        // deaf, for good.  Stopping the codec unkeys first.
        const bool silent = now - lastCapture_ > options_.noSamplesRestart;
        const bool stalled = playback_.overdue(now);
        if (audio_.failed() || silent || stalled) {
            log(silent    ? "No sound card samples for 10 s: restarting the codec"
                : stalled ? "Playback did not finish 2 s after the frame's length: releasing PTT, restarting the codec"
                          : "The sound device stopped: restarting the codec");
            if (!silent) modem_.playbackDeviceFailed();  // review 2026-12-07 P2
            std::string fault;
            stopCodec(fault);
            codecStartAt_ = now + (silent ? 1s : 2s);
        }
    }

    if (now >= nextPoll_) {
        modem_.poll();  // MainPoll
        nextPoll_ += protocol::Modem::kPollInterval;
        if (nextPoll_ <= now) nextPoll_ = now + protocol::Modem::kPollInterval;  // fell behind
    }
}

// ---------------------------------------------------------------- host

void Engine::commandLine(std::string_view line) {
    if (options_.hostSettings.commandTrace) log("Command Trace FROM Host: " + std::string(line));
    processor_.process(line);
}

void Engine::dataBlock(std::span<const std::uint8_t> block) { modem_.outbound().add(block); }

void Engine::hostConnected() {
    log("Host connected");
    if (listenForNextHost_) {
        modem_.setListen(*listenForNextHost_);
        listenForNextHost_.reset();
    }
}

void Engine::hostLost() {
    log("Host closed the command connection");
    if (options_.exitWhenHostLeaves) {
        running_ = false;  // Main.blnClosing
        return;
    }
    // Not upstream (review 2026-12-07 I4): ARDOP_Win exits, which ends any
    // session by silence.  Staying up, the TNC must not go on ACKing data
    // no one receives, sending what a dead host queued, or answering calls
    // for no one: end the session at once (ABORT), purge the queue, and
    // stop listening until the next host connects.
    if (!listenForNextHost_) listenForNextHost_ = modem_.listen();
    modem_.abortNow();
    modem_.setListen(false);
    log("No host: any session ended, LISTEN off until a host connects");
}

bool Engine::initRadioPorts(std::string& fault) {
    const auto& r = options_.hostSettings.radio;
    const rig::RadioPorts ports{.ctrlPort = r.ctrlPort,
                                .ctrlPortBaud = r.ctrlPortBaud,
                                .ctrlPortDtr = r.ctrlPortDtr,
                                .ctrlPortRts = r.ctrlPortRts,
                                .pttPort = r.pttPort,
                                .pttDtr = r.pttDtr,
                                .pttRts = r.pttRts};
    return radio_.initPorts(ports, fault);
}

// rx-20261207-123456.wav, tx-20261207-123501-0007-DISC.wav (UTC).
std::string Engine::wavPath(std::string_view kind, std::string_view label) {
    const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    std::string name = std::string(kind) + "-" + stamp;
    if (kind == "tx") {
        char n[8];
        std::snprintf(n, sizeof n, "%04d", ++txWavCount_ % 10000);
        name += std::string("-") + n;
        std::string clean;
        for (const char c : label.substr(0, label.find_first_of(" _")))
            clean.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '.' ? c : '-');
        if (!clean.empty()) name += "-" + clean;
    }
    return (std::filesystem::path(options_.wavDir) / (name + ".wav")).string();
}

// ---------------------------------------------------------------- codec

bool Engine::startCodec(std::string& fault) {
    // tmrStartCODEC_Tick: stop a running codec first, reset the receiver.
    if (codecRunning_) {
        std::string ignored;
        stopCodec(ignored);
    }
    modem_.resetReceiveBuffersAfterCodecRestart();
    audio_.selectDevices(options_.hostSettings.captureDevice, options_.hostSettings.playbackDevice);
    if (!audio_.start(fault)) {
        log("StartCodec: " + fault);
        debug("[Main.StartCodec] CODEC Start Failed");
        return false;
    }
    debug("[Main.StartCodec] Successful start of codec");
    codecRunning_ = true;
    codecStartAt_.reset();
    lastCapture_ = clock_();
    if (!options_.wavDir.empty()) {
        std::string error;
        std::error_code ec;
        std::filesystem::create_directories(options_.wavDir, ec);
        const auto path = wavPath("rx");
        if (rxWav_.open(path, 12000, error))
            log("Recording received audio to " + path);
        else
            log("--write-wav: " + error);
    }
    if (onCodecStarted_) onCodecStarted_();
    modem_.codecStarted();
    return true;
}

bool Engine::stopCodec(std::string& /*fault*/) {
    codecStartAt_.reset();
    audio_.stop();
    rxWav_.close();
    codecRunning_ = false;
    modem_.codecStopped();
    debug("[Main.StopCodec] = True");
    return true;
}

// ---------------------------------------------------------------- playback

bool Engine::Playback::play(std::span<const std::int16_t> samples) {
    const double gain = driveGain(engine_.options_.hostSettings.driveLevel);
    frame_.resize(samples.size());
    std::ranges::transform(samples, frame_.begin(), [gain](std::int16_t s) {
        return static_cast<std::int16_t>(std::lround(s * gain));
    });
    written_ = engine_.audio_.writePlayback(frame_);  // the end is detected in pump()
    if (!engine_.options_.wavDir.empty()) {
        std::string error;
        if (!audio::writeWav(engine_.wavPath("tx", engine_.modem_.lastWaveName()), 12000, frame_, error))
            engine_.log("--write-wav: " + error);
    }
    active_ = true;
    // 12 kHz: the frame's own length, then kOverrun for device latency.
    deadline_ = engine_.clock_() +
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::duration<double, std::milli>(1000.0 * static_cast<double>(frame_.size()) / 12000.0)) +
                kOverrun;
    return engine_.codecRunning_;
}

void Engine::Playback::stop() {
    active_ = false;
    frame_.clear();
    written_ = 0;
    engine_.audio_.discardPlayback();
}

void Engine::Playback::keyRadio(bool keyed) {
    if (engine_.options_.hostSettings.radio.present) engine_.radio_.ptt(keyed, engine_.clock_());
}

bool Engine::Playback::pump() {
    if (!active_) return false;
    if (written_ < frame_.size())
        written_ += engine_.audio_.writePlayback(std::span<const std::int16_t>(frame_).subspan(written_));
    if (written_ < frame_.size() || engine_.audio_.playbackPending() > 0) return false;
    active_ = false;
    return true;
}

}  // namespace ardop::tnc
