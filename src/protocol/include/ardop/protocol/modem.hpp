// The modem: ARDOP_Win 1.0.2.9's protocol driver, single-threaded.
//
// Upstream spreads this over threads: the sound card capture thread
// (Main.ProcessCapturedData -> ARDOPprotocol.ProcessNewSamples, the busy
// detector), the 40 ms UI timer (Main.MainPoll: playback completion, PTT,
// frame repeats), System.Timers.Timer threads (the protocol's timeouts) and
// the host interface.  Here every one of those is a call on one thread:
// capture() per capture block, poll() per tick, the host's commands in
// between, with an injected clock.  Two modems can then be wired together
// in memory and run faster than real time.
//
// Transmission is samples and PTT: sendFrame() prepares a frame (upstream's
// memWaveStream), poll() plays it through the Transmitter and keys PTT
// (to the host as "PTT TRUE", or the radio), and the audio side calls
// playbackFinished() when the buffer has drained.
//
// FEC (modem_fec.cpp) and the ARQ engine (modem_arq.cpp) are in their own
// files; docs/PORTING.md says what is ported and where it differs.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/core/busy_detector.hpp"
#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/frame_receiver.hpp"
#include "ardop/core/modulator.hpp"
#include "ardop/core/vb_random.hpp"
#include "ardop/protocol/host_sink.hpp"
#include "ardop/protocol/monitor.hpp"
#include "ardop/protocol/outbound_queue.hpp"
#include "ardop/protocol/poll_timer.hpp"
#include "ardop/protocol/protocol_state.hpp"
#include "ardop/protocol/session_stats.hpp"

namespace ardop::protocol {

/// The playback side of the audio module.
class Transmitter {
public:
    virtual ~Transmitter() = default;
    /// Start playing 12 kHz samples (upstream: a new DirectSound buffer).
    /// The modem treats sound as playing until Modem::playbackFinished().
    /// False if the device failed; the modem releases PTT.
    virtual bool play(std::span<const std::int16_t> samples) = 0;
    /// Stop the current playback at once (AbortSoundStream).  No
    /// playbackFinished() is expected afterwards.
    virtual void stop() {}
    /// RCB.RadioControl: key the radio directly.
    virtual void keyRadio(bool /*keyed*/) {}
};

class Modem : private core::FrameReceiver::Listener {
public:
    using Clock = std::function<TimePoint()>;
    /// Main.tmrPoll's interval: how often the owner should call poll().
    static constexpr std::chrono::milliseconds kPollInterval{40};

    Modem(Settings settings, HostSink& host, Transmitter& transmitter, Clock clock = {});

    // --- Audio side ---

    /// ProcessCapturedData for one capture block (upstream: 1024 samples):
    /// dropped while sound is playing, else the receive state machine, then
    /// (in DISC) the busy detector.
    void capture(std::span<const std::int16_t> block);
    /// The playback buffer has drained (upstream: Status.Playing false).
    void playbackFinished() noexcept { playbackDone_ = true; }
    /// MainPoll: timers, playback completion and PTT release, frame repeats.
    void poll();
    /// StartCodec succeeded: DISC, radio PTT off, transmission allowed.
    void codecStarted();
    /// StopCodec: release PTT, stop playback, OFFLINE.
    void codecStopped();
    /// HandlePendingPlaybackDeviceFailure's blnFramePending = False: the
    /// sound device failed (or stalled), so the frame waiting to be repeated
    /// is dropped rather than played after the restart.  The application
    /// then stops the codec.  A restart for capture silence keeps it, as
    /// upstream does.
    void playbackDeviceFailed() noexcept { framePending_ = false; }
    /// ResetReceiveBuffersAfterCodecRestart.
    void resetReceiveBuffersAfterCodecRestart();

    // --- Host side ---

    [[nodiscard]] Settings& settings() noexcept { return settings_; }
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }

    /// SetARDOPProtocolState: side effects per state and NEWSTATE to the host.
    void setProtocolState(ProtocolState state);
    [[nodiscard]] ProtocolState protocolState() const noexcept { return state_; }
    [[nodiscard]] ArqSubState arqState() const noexcept { return arqState_; }

    /// The Listen property (LISTEN command).  Setting it (to either value)
    /// restarts the leader search and goes to DISC; true also drops buffered
    /// audio, forces a full-range leader search and clears the busy detector.
    void setListen(bool listen);
    [[nodiscard]] bool listen() const noexcept { return listen_; }
    /// The Monitor property: show unconnected ARQ/FEC traffic in DISC.
    void setMonitor(bool monitor) noexcept { monitor_ = monitor; }
    [[nodiscard]] bool monitor() const noexcept { return monitor_; }

    /// The outbound queue (the host's data, BUFFER reports).
    [[nodiscard]] OutboundQueue& outbound() noexcept { return queue_; }
    [[nodiscard]] const OutboundQueue& outbound() const noexcept { return queue_; }
    /// GetDataFromQueue: take() plus Connection.bytesSent.
    OutboundQueue::Bytes getDataFromQueue(int length);

    [[nodiscard]] const Connection& connection() const noexcept { return connection_; }
    /// InitializeConnection, with ClearTuningStats and ClearQualityStats.
    void initializeConnection();
    [[nodiscard]] bool connected() const noexcept { return arqConnected_; }
    [[nodiscard]] bool pending() const noexcept { return pending_; }
    /// The Repeating property: whether MainPoll may replay a pending frame.
    [[nodiscard]] bool repeating() const noexcept { return discRepeating_ || state_ != ProtocolState::irsToIss; }

    // --- FEC and unconnected frames (modem_fec.cpp) ---

    /// StartFEC (FECSEND TRUE uses empty `data` and the queue): validate,
    /// then send the ID frame or the first data frame.  In FECSend the data
    /// is only queued.  Upstream waits up to 1 s for data to arrive and
    /// then for any playback to end; here an empty queue is refused at once
    /// and the start is held until playback ends.
    bool startFec(std::span<const std::uint8_t> data, std::string_view mode, int repeats, bool sendId);
    /// Abort (FECSEND FALSE, ABORT): takes effect when the current frame ends.
    void abort();
    /// Not upstream (review 2026-12-07 I4): ABORT's dirty disconnect at
    /// once, in any state, for a TNC whose host has gone: nothing pending or
    /// repeating, the outbound queue purged, DISC.  Unlike abort() it leaves
    /// no ABORT flag behind to end the next call.  A frame already playing
    /// finishes.
    void abortNow();
    /// Main.SendID (SENDID): the ID frame, optionally with CW ID, played at
    /// once if nothing is playing.  The host also gets it as IDF data.
    void sendId(bool withCwId);
    /// CWIDToolStripMenuItem_Click: the FSK CW ID alone ("DE <call>"),
    /// unless something is playing.
    void sendFskCwId();
    /// Main.Send5Sec50BaudTwoTone (host TWOTONETEST): 5 s of the 50 baud
    /// two-tone leader, unless something is already playing.
    void sendTwoToneTest();
    /// SendPING (PING target n): a Ping frame repeated up to n times.
    bool sendPing(std::string_view myCall, std::string_view targetCall, int repeats);

    // --- ARQ (modem_arq.cpp) ---

    /// SendARQConnectRequest (ARQCALL target n, with arqConReqRepeats = n):
    /// ISS, sending ConReq until the target answers or the repeats run out.
    bool sendArqConnectRequest(std::string_view myCall, std::string_view targetCall);
    /// Break (host BREAK): in IRS, BREAK at the next opportunity.
    void breakCommand();
    /// Host DISCONNECT: true ("DISCONNECT NOW TRUE") in IDLE, IRS, ISS or
    /// IRStoISS, where the DISC goes out at the next opportunity; false
    /// ("DISCONNECT IGNORED") otherwise.
    bool disconnect();
    /// bytCurrentFrameType: the data mode of the session (even type).
    [[nodiscard]] std::uint8_t currentFrameType() const noexcept { return currentFrameType_; }
    /// intAvgQuality: the exponential average of ACK/NAK qualities.
    [[nodiscard]] int averageQuality() const noexcept { return avgQuality_; }
    /// stcTuningStats: link turnovers and gear shifts (cleared with the
    /// rest of the statistics at each InitializeConnection).
    [[nodiscard]] int linkTurnovers() const noexcept { return linkTurnovers_; }
    [[nodiscard]] int shiftUps() const noexcept { return shiftUps_; }
    [[nodiscard]] int shiftDowns() const noexcept { return shiftDowns_; }

    // --- Transmit (Main.vb) ---

    /// SendFrame: make `samples` the frame to play `delayMs` from now and mark
    /// it pending.  Upstream blocks the caller (up to 10 s) while sound is
    /// playing; here a frame sent during playback is held and takes effect
    /// once poll() has handled the end of playback (docs/PORTING.md).
    void sendFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs = 0);
    /// PlaySoundStream: key PTT and play the prepared frame.
    bool playSoundStream();
    /// AbortSoundStream: stop playback and release PTT.
    void abortSoundStream();
    /// KeyPTT: "PTT TRUE"/"PTT FALSE" to the host, or the radio.
    void keyPtt(bool keyed);

    [[nodiscard]] bool soundIsPlaying() const noexcept { return soundStreamPlay_ && !playbackDone_; }
    /// MainPoll's gate for the Send menu (ID frame, two-tone test, CW ID):
    /// DISC with nothing playing.  The GUI enables the menu from display
    /// state, which trails the engine, so each action tests it again where
    /// it runs (review 2026-12-07 P4).
    [[nodiscard]] bool sendMenuEnabled() const noexcept { return state_ == ProtocolState::disc && !soundIsPlaying(); }
    [[nodiscard]] bool framePending() const noexcept { return framePending_; }
    [[nodiscard]] bool pttKeyed() const noexcept { return lastPtt_; }
    /// strLastWavStream: the name of the prepared frame.
    [[nodiscard]] const std::string& lastWaveName() const noexcept { return lastWaveName_; }
    /// intFrameRepeatInterval, ms.
    [[nodiscard]] int frameRepeatInterval() const noexcept { return frameRepeatInterval_; }
    /// When PTT was last released (dttStartRTMeasure).
    [[nodiscard]] TimePoint pttReleasedAt() const noexcept { return startRtMeasure_; }

    /// The monitor feed (monitor.hpp): what ARDOP_Win's main window shows,
    /// posted where upstream queues it on queTNCStatus.  With no sink the
    /// feed costs nothing.
    using MonitorSink = std::function<void(const monitor::Event&)>;
    void setMonitorSink(MonitorSink sink) { monitorSink_ = std::move(sink); }

    /// Called with each frame given to sendFrame (the samples, the name and
    /// the delay), when it is given: the conformance tests compare these
    /// with what ARDOP_Win passed to its SendFrame.
    using FrameObserver = std::function<void(std::span<const std::int32_t>, std::string_view, int)>;
    void setFrameObserver(FrameObserver observer) { frameObserver_ = std::move(observer); }

    /// LogStats: with AccumulateStats on, the statistics of each ARQ session
    /// that connected, when it ends (DISC or END received, or the session
    /// timed out), for the application to append to
    /// ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log (session_stats.hpp).
    using SessionStatsSink = std::function<void(const SessionStats&)>;
    void setSessionStatsSink(SessionStatsSink sink) { sessionStatsSink_ = std::move(sink); }

    /// Logs.WriteDebug: the lines ARDOP_Win writes to its debug log
    /// (ARDOP_WinTNC_Debug_<yyyyMMdd>.log), with upstream's text, at the
    /// points upstream writes them.  Most are gated by MCB.DebugLog, a few
    /// by MCB.CommandTrace; `enabled` is asked for each line, before it is
    /// formatted, since the host or the setup form can change either at any
    /// time.  The application adds the timestamp.  docs/PORTING.md lists
    /// what is left out.
    enum class DebugGate : std::uint8_t { debugLog, commandTrace };
    using DebugEnabled = std::function<bool(DebugGate)>;
    using DebugSink = std::function<void(std::string_view)>;
    void setDebugLog(DebugEnabled enabled, DebugSink sink) {
        debugEnabled_ = std::move(enabled);
        debugSink_ = std::move(sink);
    }

    /// The wall clock for the UTC timestamps upstream puts in some STATUS
    /// text (TimestampEx); system_clock by default.
    using WallClock = std::function<std::chrono::system_clock::time_point()>;
    void setWallClock(WallClock clock) { wallClock_ = std::move(clock); }

    [[nodiscard]] core::FrameReceiver& receiver() noexcept { return receiver_; }
    [[nodiscard]] const core::BusyDetector& busyDetector() const noexcept { return busy_; }
    [[nodiscard]] core::BusyDetector& busyDetector() noexcept { return busy_; }

private:
    friend struct ModemTestPeer;  // tests reach the timer handlers and the ARQ internals

    TimePoint now() const { return clock_ ? clock_() : std::chrono::steady_clock::now(); }
    /// ClearTuningStats and ClearQualityStats.
    void clearStats();
    /// LogStats, if AccumulateStats is on (upstream's callers test it).
    void logStatsIfAccumulating() {
        if (settings_.accumulateStats) logStats();
    }
    void logStats();
    /// TimestampEx: "yyyy/MM/dd HH:mm:ss", UTC.
    std::string timestampEx() const;

    // FrameReceiver::Listener: protocol decisions on the receive path.
    bool discardInput() override { return state_ == ProtocolState::fecSend; }
    core::FrameTypeContext frameTypeContext() override;
    core::DecodeContext decodeContext() override;
    void leaderDetected(double offsetHz, int snDb) override;
    void frameTypeDetected(int frameType) override;
    bool beforeDecode(int frameType) override;
    void frameReceived(int frameType, const core::DecodedFrame& frame) override;

    // FEC (modem_fec.cpp)
    void startFecTransmit(const std::vector<std::uint8_t>& data, bool sendId);
    void processRcvdFecDataFrame(int frameType, const std::vector<std::uint8_t>& data, bool ok);
    void processUnconnectedConReqFrame(int frameType, const core::DecodedFrame& frame);
    void processPingFrame(const core::DecodedFrame& frame);
    /// AddTagToDataAndSendToHost.
    void addTagToDataAndSendToHost(std::span<const std::uint8_t> data, std::string_view tag);
    [[nodiscard]] bool isCallToMe(std::string_view target) const;
    /// IsCallToMe: also sets `replySessionId` when it is.
    bool isCallToMe(std::string_view caller, std::string_view target, std::uint8_t& replySessionId) const;
    /// The encoder and modulator ARDOPprotocol uses for a data frame;
    /// std::nullopt where upstream would throw (`fsk600` false: Mod4FSKData
    /// on a 600 baud frame, as GetNextFECFrame's first frame after an ID).
    /// `leaderMs` 0 is MCB.LeaderLength.
    std::optional<core::Samples> modulateDataFrame(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                                   bool fsk600 = true, int leaderMs = 0) const;
    std::string idFrameName(std::string_view call) const;
    // ARQ (modem_arq.cpp)
    void processRcvdArqFrame(int frameType, const core::DecodedFrame& frame);
    /// IRStoISS: a data frame answered with BREAK, an ACK making this
    /// station the ISS.  False for any other frame.  `beforeDecode`: from
    /// ProcessNewSamples' intercept (it picks upstream's debug text).
    bool irsToIssFrame(int frameType, bool beforeDecode);
    void sendData(bool restoreQueue);
    void sendDataFrame();  // the rest of SendData, after any 10 minute ID
    bool send10MinId();
    [[nodiscard]] int irsNegotiateBw(int conReqType);
    void calculateOptimumLeader(int reportedReceivedLeaderMs, int leaderSentMs);
    /// GetNextFrameData: the next data frame's type and bytes; with
    /// `initialize`, the session's mode list (and clears the pending frame).
    OutboundQueue::Bytes getNextFrameData(int& upDn, std::uint8_t& frameTypeToSend, bool& psk, bool initialize);
    void initializeFrameData();
    void computeQualityAvg(int reportedQuality);
    void gearshift9();
    bool checkForDisconnect();
    bool cancelPendingArqConnection();
    void sendControl(std::uint8_t frameType, std::uint8_t sessionId, int leaderMs, int delayMs);
    void sendAck(int quality, int leaderMs, int delayMs);
    void sendEndId(int leaderMs);
    void endSessionOnDisc();
    /// Runs `fn` now if nothing is playing, else once poll() has handled the
    /// end of playback: upstream's callers block in SendFrame or StartFEC
    /// until then.
    void whenSilent(std::function<void()> fn);

    // Debug log (setDebugLog): `If MCB.DebugLog Then Logs.WriteDebug(...)`.
    [[nodiscard]] bool debugging(DebugGate gate = DebugGate::debugLog) const {
        return debugSink_ && debugEnabled_ && debugEnabled_(gate);
    }
    void debug(std::string_view text, DebugGate gate = DebugGate::debugLog) const {
        if (debugging(gate)) debugSink_(text);
    }
    /// The debug lines for a frame type decision (MinimalDistanceFrameType).
    void debugFrameType(int frameType) const;
    /// The debug lines DecodeFrame and its decoders write for a frame.
    void debugDecodedFrame(int frameType, const core::DecodedFrame& frame) const;

    // Monitor feed.
    void post(monitor::Event event) const {
        if (monitorSink_) monitorSink_(event);
    }
    /// lblQuality and ConstellationPlot, if the demodulator plotted one.
    void postConstellation();
    /// DecodeFrame's lblRcvFrame text.
    [[nodiscard]] std::string receivedLabel(int frameType, const core::DecodedFrame& frame) const;
    /// UpdateWaterfall / UpdateSpectrum: one line per 1024 captured samples.
    void postSpectrum(std::span<const std::int16_t> block);

    /// Main.UpdateBusyDetector (graphics disabled): BUSY TRUE/FALSE in DISC.
    void updateBusyDetector(std::span<const std::int16_t> block);
    /// GetNextFrame: whether MainPoll should repeat the frame just played.
    bool getNextFrame();
    bool getNextFecFrame();
    bool getNextArqFrame();
    /// SendFrame, then the rest of an upstream handler that continued after
    /// SendFrame returned: at once, or once a held frame is accepted.
    void sendFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs,
                   std::function<void()> then);
    void prepareFrame(std::span<const std::int32_t> samples, std::string_view name, int delayMs);
    /// CompletePlaybackIfStopped.
    bool completePlaybackIfStopped();
    /// EncodeModulate.CreateWaveStream: frames under 1000 samples are
    /// refused (the previous frame stays).
    void createWaveStream(std::span<const std::int32_t> samples);
    /// Mod4FSKData for a control or ID frame; leaderMs 0 is MCB.LeaderLength.
    core::Samples modulate4Fsk(const std::optional<core::EncodedFrame>& encoded, int leaderMs) const;

    /// PollARQTimeout (MainPoll, while connected).
    bool pollArqTimeout();
    /// ComputeInterFrameInterval.
    [[nodiscard]] int computeInterFrameInterval(int requestedMs) const noexcept;
    void runTimers(TimePoint t);
    void sendTimeoutElapsed();        // tmrSendTimeout
    void irsPendingTimeoutElapsed();  // tmrIRSPendingTimeout
    void finalIdElapsed();            // tmrFinalID

    Settings settings_;
    HostSink& host_;
    Transmitter& tx_;
    Clock clock_;
    WallClock wallClock_;
    FrameObserver frameObserver_;
    SessionStatsSink sessionStatsSink_;
    struct LastPing {  // stcLastPing
        std::string sender;
        std::chrono::system_clock::time_point received;  // UTC
        int snDb = 0, quality = 0;
    };
    std::optional<LastPing> lastPing_;
    MonitorSink monitorSink_;
    DebugEnabled debugEnabled_;
    DebugSink debugSink_;
    monitor::LevelMeter levelMeter_;
    monitor::SpectrumAnalyser monitorSpectrum_;  // the waterfall's FFT, apart from the busy detector's
    core::Modulator modulator_;
    core::FrameReceiver receiver_;
    core::BusyDetector busy_;
    core::BusySpectrum spectrum_;
    OutboundQueue queue_;
    Connection connection_;
    vb::Random rnd_;

    // ARDOPprotocol
    ProtocolState state_ = ProtocolState::offline;  // Globals.ARDOPState
    ArqSubState arqState_ = ArqSubState::issConReq;  // ARQState (enum default 0)
    bool listen_ = true;
    bool monitor_ = true;
    bool arqConnected_ = false;   // blnARQConnected
    bool arqDisconnect_ = false;  // blnARQDisconnect (host DISCONNECT)
    bool pending_ = false;        // blnPending
    bool discRepeating_ = false;  // blnDISCRepeating
    bool enbArqRpt_ = false;      // blnEnbARQRpt
    bool timeoutTriggered_ = false;
    int frameRepeatInterval_ = 2000;  // intFrameRepeatInterval
    int rmtLeaderMeas_ = 0;           // intRmtLeaderMeas
    static constexpr int kArqDefaultDlyMs = 100;  // intARQDefaultDlyMs
    int lastFrameIdToHost_ = 0;   // intLastFrameIDToHost
    int lastFailedFrameId_ = 0;   // intLastFailedFrameID
    std::vector<std::uint8_t> failedData_;  // bytFailedData
    std::string finalIdCallsign_;  // strFinalIDCallsign
    bool abort_ = false;           // blnAbort
    bool sendIdFrame_ = false;     // blnSendIDFrame
    int fecFramesSent_ = 0;        // intFECFramesSent
    std::string fecMode_;          // strFECMode
    std::uint8_t frameType_ = 0;   // bytFrameType (FEC)
    core::FrameParameters fecParams_{};  // FrameInfo outputs (intNumCar, strMod, intDataLen...)
    std::uint8_t lastDataFrameSent_ = 0;  // bytLastDataFrameSent
    int pingRepeats_ = 0;          // intPINGRepeats
    bool pingRepeating_ = false;   // blnPINGrepeating
    int repeatCount_ = 0;          // intRepeatCount
    std::uint8_t pendingSessionId_ = 0;  // bytPendingSessionID
    std::uint8_t lastArqSessionId_ = 0;  // bytLastARQSessionID
    // ProcessRcvdFECDataFrame
    std::optional<std::vector<std::uint8_t>> lastFecDataToHost_;  // bytLastFECDataPassedToHost (Nothing at first)
    std::string lastConReqToHost_;  // ProcessUnconnectedConReqFrame's Static
    // ARQ
    std::span<const std::uint8_t> frameTypesForBw_;    // bytFrameTypesForBW
    std::span<const std::uint8_t> shiftUpThresholds_;  // bytShiftUpThresholds
    int frameTypePtr_ = 0;                  // intFrameTypePtr
    std::uint8_t currentFrameType_ = 0;     // bytCurrentFrameType
    int shiftUpDn_ = 0;                     // intShiftUpDn
    int avgQuality_ = 0;                    // intAvgQuality
    int nakCtr_ = 0, ackCtr_ = 0;           // intNAKctr, intACKctr
    bool lastFrameSentData_ = false;        // blnLastFrameSentData
    std::uint8_t lastArqDataFrameAcked_ = 0;  // bytLastARQDataFrameACKed
    int lastArqDataFrameToHost_ = -1;       // intLastARQDataFrameToHost
    bool breakCmd_ = false;                 // blnBREAKCmd
    int lastAckedDataFrameType_ = 0;        // Main.bytLastACKedDataFrameType
    int arqRtMeasuredMs_ = 0;               // intARQRTmeasuredMs
    TimePoint lastLeaderDetect_;            // dttLastLeaderDetect
    OutboundQueue::Bytes qDataInProcess_;   // SendData's Static bytQDataInProcess
    std::string conReqCaller_, conReqTarget_;  // ProcessRcvdARQFrame's Static strCallsigns
    int linkTurnovers_ = 0, shiftUps_ = 0, shiftDowns_ = 0;  // stcTuningStats
    TimePoint timeoutTrip_;        // dttTimeoutTrip
    TimePoint lastFecIdSent_;      // dttLastFECIDSent
    TimePoint startRtMeasure_;     // dttStartRTMeasure
    PollTimer sendTimeout_{std::chrono::milliseconds(100)};
    PollTimer irsPendingTimeout_{std::chrono::milliseconds(15000)};
    PollTimer finalId_{std::chrono::milliseconds(5000)};
    Continuations continuations_;

    // Main
    bool codecStarted_ = false;    // blnCodecStarted
    bool soundStreamPlay_ = false;  // blnSoundStreamPlay
    bool playbackDone_ = false;     // the Transmitter reported the end
    bool framePending_ = false;     // blnFramePending
    bool lastPtt_ = false;          // blnLastPTT
    TimePoint nextPlay_;            // dttNextPlay
    std::vector<std::int16_t> wave_;  // memWaveStream
    std::string lastWaveName_;
    TimePoint playStarted_;           // dttTestStart (the debug log's "Play stop. Length")
    std::vector<std::function<void()>> whenSilent_;  // work waiting for playback to end
    // UpdateBusyDetector's Statics
    bool lastBusyStatus_ = false;
    TimePoint lastBusyStatusUpdate_;
};

}  // namespace ardop::protocol
