#include "engine.hpp"

#include <algorithm>
#include <cmath>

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

Engine::Engine(EngineOptions options, audio::AudioPort& audio, Clock clock, LogSink logSink)
    : options_(std::move(options)),
      audio_(audio),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })),
      log_(std::move(logSink)),
      server_(options_.tcp, *this),
      link_(server_),
      playback_(*this),
      modem_(options_.settings, link_, playback_, clock_),
      processor_(modem_, link_, *this, options_.hostSettings),
      captureBuffer_(1024) {
    link_.setTrace([this](std::string_view text) {
        if (options_.hostSettings.commandTrace) log("Command Trace " + std::string(text));
    });
}

bool Engine::start(std::string& error) {
    if (!server_.listen(error)) return false;
    log("Host interface on " + options_.tcp.address + " ports " + std::to_string(server_.commandPort()) + "," +
        std::to_string(server_.dataPort()));
    started_ = clock_();
    nextPoll_ = started_ + protocol::Modem::kPollInterval;
    codecStartPending_ = options_.codecStartDelay.count() >= 0;
    return true;
}

void Engine::shutdown() {
    server_.close();
    std::string fault;
    if (codecRunning_) stopCodec(fault);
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

    // tmrStartCODEC.
    if (codecStartPending_ && !codecRunning_ && now - started_ >= options_.codecStartDelay) {
        codecStartPending_ = false;
        std::string fault;
        if (!startCodec(fault)) log("StartCodec failed: " + fault);
    }

    if (codecRunning_) {
        // ProcessCapturedData, a block at a time.
        for (;;) {
            const auto n = audio_.readCapture(captureBuffer_);
            if (n == 0) break;
            modem_.capture(std::span<const std::int16_t>(captureBuffer_).first(n));
            if (n < captureBuffer_.size()) break;
        }
        if (playback_.pump()) modem_.playbackFinished();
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

void Engine::hostConnected() { log("Host connected"); }

void Engine::hostLost() {
    log("Host closed the command connection");
    if (options_.exitWhenHostLeaves) running_ = false;  // Main.blnClosing
}

// ---------------------------------------------------------------- codec

bool Engine::startCodec(std::string& fault) {
    // tmrStartCODEC_Tick: stop a running codec first, reset the receiver.
    if (codecRunning_) {
        std::string ignored;
        stopCodec(ignored);
    }
    modem_.resetReceiveBuffersAfterCodecRestart();
    if (!audio_.start(fault)) {
        log("StartCodec: " + fault);
        return false;
    }
    codecRunning_ = true;
    codecStartPending_ = false;
    modem_.codecStarted();
    return true;
}

bool Engine::stopCodec(std::string& /*fault*/) {
    audio_.stop();
    codecRunning_ = false;
    modem_.codecStopped();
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
    active_ = true;
    return engine_.codecRunning_;
}

void Engine::Playback::stop() {
    active_ = false;
    frame_.clear();
    written_ = 0;
    engine_.audio_.discardPlayback();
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
