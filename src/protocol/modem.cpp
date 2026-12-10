// The modem's state, capture path, poll tick and timers: ARDOPprotocol.vb
// (state, Listen, the timers) and Main.vb (ProcessCapturedData, MainPoll,
// SendFrame, PlaySoundStream, KeyPTT, UpdateBusyDetector), ARDOP_Win 1.0.2.9.

#include "ardop/protocol/modem.hpp"

#include <algorithm>
#include <cstdio>

#include "ardop/core/callsign.hpp"
#include "ardop/core/vb.hpp"
#include "text.hpp"

namespace ardop::protocol {

using namespace std::chrono_literals;

namespace {

core::ReceiveSettings receiveSettings(const Settings& s) {
    core::ReceiveSettings r;
    r.confirmCrcWithParity = s.confirmCrcWithParity;
    r.tuningRange = s.tuningRange;
    r.squelch = s.squelch;
    r.slowCpu = s.slowCpu;
    r.accumulateStats = s.accumulateStats;
    return r;
}

}  // namespace

Modem::Modem(Settings settings, HostSink& host, Transmitter& transmitter, Clock clock)
    : settings_(std::move(settings)),
      host_(host),
      tx_(transmitter),
      clock_(std::move(clock)),
      receiver_(core::Demodulator(modulator_.leaderTemplate(), receiveSettings(settings_), clock_),
                settings_.leaderLength),
      busy_(clock_),
      queue_([this](int n) { host_.command("BUFFER " + std::to_string(n)); }) {
    const auto t = now();
    connection_ = initialConnection(settings_, t);  // Main.InitializeFromIni
    timeoutTrip_ = t;
    lastFecIdSent_ = t;
    startRtMeasure_ = t;
    nextPlay_ = t;
    lastBusyStatusUpdate_ = t - 8s;
}

// ---------------------------------------------------------------- state

void Modem::setProtocolState(ProtocolState state) {
    if (state_ == state) return;
    // Adopted fix (2026-10-30/31): an ARQ session always ends with an empty
    // outbound queue, whatever path reaches DISC or OFFLINE (LISTEN, a
    // codec restart), so old data cannot go out on the next connection.
    if ((state == ProtocolState::disc || state == ProtocolState::offline) &&
        (state_ == ProtocolState::iss || state_ == ProtocolState::irs || state_ == ProtocolState::irsToIss ||
         state_ == ProtocolState::idle) &&
        (queue_.queued() > 0 || !queue_.beingSent().empty()))
        queue_.clear();
    state_ = state;
    post(monitor::State{state_});  // lblState
    switch (state_) {
        case ProtocolState::disc:
            arqDisconnect_ = false;  // always clear the host's ARQ disconnect flag
            arqConnected_ = false;
            pending_ = false;
            break;
        case ProtocolState::fecSend:
            initializeConnection();
            lastFrameIdToHost_ = -1;
            lastFailedFrameId_ = -1;
            failedData_.clear();
            break;
        case ProtocolState::iss:
        case ProtocolState::idle:
            framePending_ = false;  // cancel any repeating frame before new data
            enbArqRpt_ = false;
            break;
        default: break;
    }
    if (host_.hostConnected()) host_.command(std::string("NEWSTATE ").append(hostName(state_)));
}

void Modem::setListen(bool listen) {
    listen_ = listen;
    if (listen_) {
        receiver_.reset();
        receiver_.demodulator().forceCoarseSearch();
        busy_.clear();
    } else {
        receiver_.searchForLeader();
    }
    setProtocolState(ProtocolState::disc);
}

void Modem::resetReceiveBuffersAfterCodecRestart() {
    receiver_.reset();
    receiver_.demodulator().forceCoarseSearch();
}

std::string Modem::timestampEx() const {
    using namespace std::chrono;
    const auto t = wallClock_ ? wallClock_() : system_clock::now();
    const auto day = floor<days>(t);
    const year_month_day ymd{day};
    const hh_mm_ss hms{floor<seconds>(t - day)};
    char text[64];
    std::snprintf(text, sizeof text, "%04d/%02u/%02u %02d:%02d:%02d", static_cast<int>(ymd.year()),
                  static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()), static_cast<int>(hms.hours().count()),
                  static_cast<int>(hms.minutes().count()), static_cast<int>(hms.seconds().count()));
    return text;
}

void Modem::initializeConnection() {
    connection_ = initialConnection(settings_, now());
    clearStats();
}

OutboundQueue::Bytes Modem::getDataFromQueue(int length) {
    auto data = queue_.take(length);
    connection_.bytesSent += static_cast<int>(data.size());
    return data;
}

void Modem::codecStarted() {
    setProtocolState(ProtocolState::disc);
    if (settings_.radioControl) tx_.keyRadio(false);  // insurance for PTT off
    codecStarted_ = true;
}

void Modem::codecStopped() {
    // ReleasePlaybackResources
    soundStreamPlay_ = false;
    playbackDone_ = false;
    if (lastPtt_) keyPtt(false);
    tx_.stop();
    codecStarted_ = false;
    setProtocolState(ProtocolState::offline);
}

// ---------------------------------------------------------------- capture

void Modem::capture(std::span<const std::int16_t> block) {
    if (monitorSink_) {  // prgReceiveLevel: the peak is tracked while playing too
        if (const auto level = levelMeter_.block(block, soundIsPlaying())) post(monitor::ReceiveLevel{*level});
    }
    // While playing, the capture is the station's own transmission.
    if (soundIsPlaying()) return;
    auto& rs = receiver_.demodulator().settings();  // the host may change these at any time
    rs.tuningRange = settings_.tuningRange;
    rs.squelch = settings_.squelch;
    rs.slowCpu = settings_.slowCpu;
    rs.accumulateStats = settings_.accumulateStats;
    receiver_.setLeaderLengthMs(settings_.leaderLength);
    receiver_.process(block, *this);
    if (state_ == ProtocolState::disc) updateBusyDetector(block);
    if (monitorSink_) postSpectrum(block);
}

void Modem::postSpectrum(std::span<const std::int16_t> block) {
    monitorSpectrum_.feed(block, [this](std::vector<float> power) {
        const auto lines = core::busyTuneLines(extractArqBandwidth(settings_.arqBandwidth), settings_.tuningRange);
        // UpdateWaterfall's tuning-line colour (after this block's busy decision).
        using L = monitor::Spectrum::TuningLines;
        L colour = L::busy;
        if (settings_.busyDet == 0)
            colour = L::detectionOff;
        else if (state_ == ProtocolState::disc && !lastBusyStatus_)
            colour = L::clear;
        post(monitor::Spectrum{std::move(power), lines.low, lines.high, colour});
    });
}

void Modem::updateBusyDetector(std::span<const std::int16_t> block) {
    const auto bins = spectrum_.feed(block);
    if (!bins) return;
    if (state_ != ProtocolState::disc) return;
    const auto t = now();
    if (settings_.busyDet == 0) {  // disabled: BUSY FALSE every 10 s
        if (t - lastBusyStatusUpdate_ > 10s) {
            post(monitor::Activity{"Busy Det Disabled"});
            host_.command("BUSY FALSE");
            lastBusyStatus_ = false;
            lastBusyStatusUpdate_ = t;
        }
        return;
    }
    const auto lines = core::busyTuneLines(extractArqBandwidth(settings_.arqBandwidth), settings_.tuningRange);
    const bool busy = busy_.detect(*bins, lines, busyDetectorBandwidth(settings_.arqBandwidth), settings_.busyDet);
    if (busy && !lastBusyStatus_) {
        host_.command("BUSY TRUE");
        post(monitor::Busy{true});
    } else if (lastBusyStatus_ && !busy) {
        host_.command("BUSY FALSE");
        post(monitor::Busy{false});
    }
    lastBusyStatus_ = busy;
}

// ---------------------------------------------------------------- transmit

void Modem::createWaveStream(std::span<const std::int32_t> samples) {
    if (samples.size() < 1000) return;  // upstream logs and keeps the previous stream
    wave_.resize(samples.size());
    // Low and high bytes of each Int32: the 16-bit two's complement wrap.
    std::ranges::transform(samples, wave_.begin(),
                           [](std::int32_t s) { return static_cast<std::int16_t>(static_cast<std::uint16_t>(s)); });
}

void Modem::whenSilent(std::function<void()> fn) {
    if (soundIsPlaying())
        whenSilent_.push_back(std::move(fn));
    else
        fn();
}

void Modem::sendFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs) {
    sendFrame(samples, name, delayMs, {});
}

void Modem::sendFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs,
                      std::function<void()> then) {
    if (frameObserver_) frameObserver_(samples, name, delayMs);
    if (!soundIsPlaying()) {
        prepareFrame(samples, name, delayMs);
        if (then) then();
        return;
    }
    whenSilent([this, held = std::vector<std::int32_t>(samples.begin(), samples.end()), n = std::string(name), delayMs,
                then = std::move(then)] {
        prepareFrame(held, n, delayMs);
        if (then) then();
    });
}

void Modem::prepareFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs) {
    nextPlay_ = now() + std::chrono::milliseconds(delayMs);
    createWaveStream(samples);
    if (samples.size() >= 1000) lastWaveName_ = name;
    debug("[Main.SendFrame] Send " + std::string(name) + "  delayed " + std::to_string(delayMs) + " ms");
    framePending_ = true;
}

bool Modem::playSoundStream() {
    if (!codecStarted_) return false;
    if (wave_.empty()) return false;  // memWaveStream is Nothing
    if (soundIsPlaying()) abortSoundStream();
    keyPtt(true);  // PTT before the sound starts
    if (!tx_.play(wave_)) {
        keyPtt(false);
        return false;
    }
    soundStreamPlay_ = true;
    playbackDone_ = false;
    playStarted_ = now();
    debug("[PlaySoundStream] " + lastWaveName_);
    post(monitor::TransmittedFrame{lastWaveName_});  // lblXmtFrame
    debug("[Main.PlaySoundStream] set blnSoundStreamPlay to True");
    return true;
}

void Modem::abortSoundStream() {
    if (soundIsPlaying()) {
        tx_.stop();
        soundStreamPlay_ = false;
        playbackDone_ = false;
    }
    keyPtt(false);
}

void Modem::keyPtt(bool keyed) {
    const auto t = now();
    if (lastPtt_ && !keyed) startRtMeasure_ = t;  // round-trip measurement starts at PTT release
    if (!settings_.radioControl)
        host_.command(keyed ? "PTT TRUE" : "PTT FALSE");
    else
        tx_.keyRadio(keyed);
    debug(std::string("[Main.KeyPTT] ").append(text::boolText(keyed)));
    lastPtt_ = keyed;
}

bool Modem::completePlaybackIfStopped() {
    if (!soundStreamPlay_ || !playbackDone_) return false;
    soundStreamPlay_ = false;
    playbackDone_ = false;
    return true;
}

core::Samples Modem::modulate4Fsk(const std::optional<core::EncodedFrame>& encoded, int leaderMs) const {
    if (!encoded) return {};
    const core::ModulationTiming timing{leaderMs == 0 ? settings_.leaderLength : leaderMs, settings_.trailerLength};
    return modulator_.mod4FskData(*encoded, timing).value_or(core::Samples{});
}

// ---------------------------------------------------------------- poll

void Modem::poll() {
    const auto t = now();
    runTimers(t);
    continuations_.run(t);

    if (arqConnected_) pollArqTimeout();

    if (completePlaybackIfStopped()) {
        if (debugging()) {
            const auto ms = std::chrono::duration<double, std::milli>(now() - playStarted_).count();
            debug("[MainPoll] Play stop. Length = " + vbFormatFixed(ms, 0, false) + " ms");  // Format(ms, "#")
        }
        keyPtt(false);
        post(monitor::TransmittedFrame{});  // clear the transmit and receive labels
        post(monitor::ReceivedFrame{});
        if (getNextFrame()) {
            if (state_ == ProtocolState::irsToIss) {  // randomise BREAK repeats: 1-2 s
                frameRepeatInterval_ = 1000 + vb::cint(rnd_.uniform() * 1000);
                debug("[Main.MainPoll2] update RepeatInterval=" + std::to_string(frameRepeatInterval_) + " ms");
            }
            nextPlay_ = now() + std::chrono::milliseconds(frameRepeatInterval_);
            debug("[Main.tmrPoll] Frame Pending");
            framePending_ = true;
        } else {
            framePending_ = false;
        }
    } else if (repeating() && framePending_ && !soundIsPlaying() && now() > nextPlay_) {
        if (debugging()) {
            const int late = vb::cint(std::chrono::duration<double, std::milli>(now() - nextPlay_).count());
            debug("[Main.MainPoll4] objProtocol.Repeating=True ProtocolState=" + std::string(displayName(state_)) +
                  "  blnFramePending=True  next Play in " + std::to_string(late) + " ms");
        }
        playSoundStream();
        framePending_ = false;
    } else if (state_ == ProtocolState::irsToIss && !soundIsPlaying() && framePending_ && now() > nextPlay_ &&
               receiver_.state() == core::FrameReceiver::State::searchingForLeader) {
        frameRepeatInterval_ = 1000 + vb::cint(rnd_.uniform() * 2000);  // BREAK repeats: 1-3 s
        debug("[Main.MainPoll1] State=SearchingForLeader send BREAK with repeat = " +
              std::to_string(frameRepeatInterval_) + " ms");
        playSoundStream();
        framePending_ = false;
    }
    // What waited for the playback to end (a SendFrame, StartFEC), after the
    // repeat decision above.
    while (!whenSilent_.empty() && !soundIsPlaying()) {
        auto fn = std::move(whenSilent_.front());
        whenSilent_.erase(whenSilent_.begin());
        fn();
    }
}

bool Modem::getNextFrame() {
    if (settings_.protocolMode == ProtocolMode::fec || state_ == ProtocolState::fecSend) {
        if (state_ == ProtocolState::fecSend || state_ == ProtocolState::fecRcv || state_ == ProtocolState::disc)
            return getNextFecFrame();
        return false;
    }
    if (arqState_ == ArqSubState::none) return false;
    return getNextArqFrame();
}

// ---------------------------------------------------------------- timers

bool Modem::pollArqTimeout() {
    if (now() - timeoutTrip_ <= std::chrono::seconds(settings_.arqTimeout)) return false;
    if (!timeoutTriggered_) {
        debug("[ARDOPprotocol.PollARQTimeout] Timeout setting SendTimeout timer to start.");
        enbArqRpt_ = false;
        timeoutTriggered_ = true;  // prevents a retrigger
        sendTimeout_.start(now());
    }
    return true;
}

int Modem::computeInterFrameInterval(int requestedMs) const noexcept {
    return std::max(1000, requestedMs + rmtLeaderMeas_);
}

void Modem::runTimers(TimePoint t) {
    if (sendTimeout_.elapsed(t)) sendTimeoutElapsed();
    if (irsPendingTimeout_.elapsed(t)) irsPendingTimeoutElapsed();
    if (finalId_.elapsed(t)) finalIdElapsed();
}

// tmrSendTimeout: the ARQ session timed out (protocol rules 1.7 and 4.0).
// Upstream waits up to 10 s for PTT to drop, sends an ID, reports
// DISCONNECTED, sleeps 2 s, then sends DISC and goes to DISC.
void Modem::sendTimeoutElapsed() {
    sendTimeout_.stop();
    const auto start = now();
    continuations_.when([this] { return !lastPtt_; }, start + 10s, [this] {
        // Adopted fix (2026-10-13): a reply can arrive while waiting for PTT
        // to drop; act only if the session has still timed out.
        if (std::chrono::duration<double>(now() - timeoutTrip_).count() <= settings_.arqTimeout) {
            timeoutTriggered_ = false;
            return;
        }
        debug("ARDOPprotocol.tmrSendTimeout]  ARQ Timeout from ProtocolState: " + std::string(displayName(state_)) +
              "  Going to DISC state");
        if (core::isValidCallsignSyntax(connection_.localCallsign)) {
            sendFrame(modulate4Fsk(core::encodeIdFrame(connection_.localCallsign, settings_.gridSquare),
                                   connection_.calcLeader),
                      idFrameName(connection_.localCallsign), kArqDefaultDlyMs);
            lastFecIdSent_ = now();
        }
        logStatsIfAccumulating();
        host_.command("DISCONNECTED");
        enbArqRpt_ = false;
        continuations_.after(now() + 2s, [this] {
            queue_.clear();
            sendFrame(modulate4Fsk(core::encodeControl(0x29, connection_.sessionId), connection_.calcLeader), "DISC",
                      kArqDefaultDlyMs, [this] {
                          frameRepeatInterval_ = computeInterFrameInterval(1500);
                          setProtocolState(ProtocolState::disc);
                          post(monitor::Busy{false});  // mnuBusy "FALSE"
                          timeoutTriggered_ = false;
                      });
        });
    });
}

// tmrIRSPendingTimeout: a connect request to this station was never completed.
void Modem::irsPendingTimeoutElapsed() {
    irsPendingTimeout_.stop();
    debug("ARDOPprotocol.tmrIRSPendingTimeout]  ARQ Timeout from ProtocolState: " + std::string(displayName(state_)) +
          "  Going to DISC state");
    host_.command("DISCONNECTED");
    host_.command(std::string("STATUS ARQ CONNECT REQUEST TIMEOUT FROM PROTOCOL STATE: ").append(displayName(state_))
                      .append(" @ ")
                      .append(timestampEx()));
    enbArqRpt_ = false;
    continuations_.after(now() + 2s, [this] {
        setProtocolState(ProtocolState::disc);
        post(monitor::Busy{false});  // mnuBusy "FALSE"
    });
}

// tmrFinalID: the ID 5 s after a session ends.
void Modem::finalIdElapsed() {
    finalId_.stop();
    debug("[ARDOPprotocol.tmrFinalID_Elapsed]  Send Final ID (" + finalIdCallsign_ + ", [" + settings_.gridSquare + "])");
    if (core::isValidCallsignSyntax(finalIdCallsign_)) {
        lastFecIdSent_ = now();
        sendFrame(modulate4Fsk(core::encodeIdFrame(finalIdCallsign_, settings_.gridSquare), 0),
                  idFrameName(finalIdCallsign_), 1000);
    }
}

}  // namespace ardop::protocol
