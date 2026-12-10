// The receive front end of DemodulateDecode12K.vb (ARDOP_Win 1.0.2.9):
// leader search and tuning, the NCO mixer and 2000 Hz frequency-sampling
// filter, symbol framing, frame sync and the 4FSK frame type.  The frame
// body demodulators build on this.
//
// One Demodulator is one objDemod: its filter state, NCO phase and leader
// search history persist for its lifetime exactly as upstream's instance
// fields and Static locals do.  Upstream reads the wall clock (`Now`) in two
// places; here it comes from an injected Clock so tests are deterministic.
//
// Bit-exact with upstream on the vectors in tests/vectors/ardop_win_trace:
// every Double stored into an Integer rounds ties-to-even through ardop::vb.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ardop/core/frame_info.hpp"

namespace ardop::core {

struct GoertzelBin {
    double real = 0;
    double imag = 0;
};

/// GoertzelRealImag: bin m (need not be an integer) of samples[ptr, ptr + n),
/// scaled by 2 / n.  Zero if the range is not inside `samples`.
[[nodiscard]] GoertzelBin goertzel(std::span<const std::int32_t> samples, int ptr, int n, double m) noexcept;

/// SwiftARDOP's refine600BaudTiming (a deviation; ReceiveSettings): the
/// offset in [-sps/2, sps/2) from `pointer` at which the first `symbolCount`
/// 600 baud symbols that carry energy (a tenth of the strongest symbol seen
/// in a coarse pass) show the cleanest tone separation, the sum over symbols
/// of max tone power / total tone power.  0 wins ties.  ARDOP_Win frames the
/// leader only to about +-8 samples, which 20-sample symbols cannot absorb.
[[nodiscard]] int refine600BaudTiming(std::span<const std::int32_t> samples, int pointer, int baud = 600,
                                      int centreFrequency = 1500, int symbolCount = 48);

/// The Hamming window GoertzelRealImagHamming applies (0.54 - 0.46 cos).
[[nodiscard]] std::vector<double> hammingWindow(int n);

/// GoertzelRealImagHamming with a window from hammingWindow(n).  Zero if
/// n <= 1 or the range is not inside `samples`.
[[nodiscard]] GoertzelBin goertzelWindowed(std::span<const std::int32_t> samples, int ptr, int n, double m,
                                           std::span<const double> window) noexcept;

/// SpectralPeakLocator: interpolated peak position (bins, relative to the
/// centre) from three adjacent Hamming-windowed bins; `centreMag` receives
/// the centre bin's magnitude.
[[nodiscard]] double spectralPeakLocator(GoertzelBin below, GoertzelBin centre, GoertzelBin above,
                                         double& centreMag) noexcept;

/// The quality Main.Update4FSKConstellation computes from 4FSK tone
/// magnitudes (4 per symbol), 0-100.  -1 where upstream leaves the quality
/// unchanged (fewer than 40 magnitudes, or not a multiple of 4).
[[nodiscard]] int fsk4Quality(std::span<const std::int32_t> toneMags) noexcept;

/// The Hanning window GoertzelRealImagHanning applies (0.5 - 0.5 cos).
[[nodiscard]] std::vector<double> hanningWindow(int n);

/// The quality Main.UpdatePhaseConstellation computes from PSK/16QAM symbol
/// phases (milliradians) and magnitudes; element 0 is skipped as upstream
/// treats it as the reference.  0-100; 0 where upstream returns early.
[[nodiscard]] int phaseQuality(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                               Modulation modulation) noexcept;
namespace detail {
/// phaseQuality, but -1 where upstream returns early (nothing is plotted or
/// counted), so a computed quality of 0 is told apart.
[[nodiscard]] int phaseQualityOrMissing(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                                        Modulation modulation) noexcept;
}  // namespace detail

/// CorrectPhaseForTuningOffset: removes a constant or linearly drifting
/// phase offset from one carrier's symbol phases.  `rampTestCountsSymbols`
/// selects upstream's 2026-10-10 fix (the ramp test counts usable symbols
/// instead of summing their signed offsets); false is 1.0.2.9.
void correctPhaseForTuningOffset(std::span<std::int16_t> phases, Modulation modulation,
                                 bool rampTestCountsSymbols = false) noexcept;

/// The MCB settings the receive front end reads.
struct ReceiveSettings {
    int tuningRange = 100;  // MCB.TuningRange (Hz)
    int squelch = 5;        // MCB.Squelch
    bool slowCpu = false;   // MCB.SlowCPU
    // The receive guard (docs/PORTING.md; confirmCrcWithParity in
    // frame_decoder.hpp): a data block whose CRC checks is accepted as
    // received only if its RS parity agrees, otherwise RS must correct it,
    // and no block may claim more bytes than it carries.  Upstream's 1.0.3.0
    // check (8f6ebc5), adopted as a receive-only deviation: off here, as
    // 1.0.2.9, so the vector conformance tests compare against ARDOP_Win;
    // the TNC turns it on (protocol::Settings).
    bool confirmCrcWithParity = false;
    // Upstream's 2026-10-10 CorrectPhaseForTuningOffset fix.  Off (1.0.2.9)
    // until a noise sweep shows it helps: see docs/PORTING.md.
    bool phaseRampFix = false;
    // SwiftARDOP's 600 baud symbol-timing refinement (refine600BaudTiming()).
    // A deliberate receive-only deviation (docs/PORTING.md): off until it is
    // checked against the ardop_win 600 baud vectors and ardopcf captures.
    bool refine600BaudTiming = false;
    // MCB.AccumulateStats ("Accum Stats"): count the ReceiveStats below.
    bool accumulateStats = true;
};

/// The part of upstream's stcTuningStats and stcQualityStats that the
/// receive front end gathers and LogStats prints (the ARQ session log).
/// Counted only with ReceiveSettings::accumulateStats, except the ConReq
/// fields and the 4FSK quality overwrite, which upstream sets regardless.
/// ClearTuningStats and ClearQualityStats: assign {}.
struct ReceiveStats {
    int leaderDetects = 0;            // SearchFor2ToneLeader3: detections
    double leaderSnAvg = 0;           // their average dblSNdBPwr (10 Hz noise bandwidth)
    int leaderSyncs = 0;              // Acquire2ToneLeaderSymbolFraming
    int frameSyncs = 0;               // AcquireFrameSyncRSB
    int goodFrameTypes = 0;           // Acquire4FSKFrameType: a type > 0
    int failedFrameTypes = 0;         //   or not
    double avgDecodeDistance = 0;     // MinimalDistanceFrameType, while connected
    int decodeDistanceCount = 0;
    int conReqSn = 0;                 // DemodDecode4FSKConReq
    int conReqQuality = 0;
    int fsk4Quality = 0;              // Update4FSKConstellation: sum of qualities
    int fsk4QualityCount = 0;         //   and how many
    std::array<int, 2> pskQuality{};  // UpdatePhaseConstellation: 4PSK, 8PSK
    std::array<int, 2> pskQualityCount{};
    int qamQuality = 0;               //   and 16QAM
    int qamQualityCount = 0;
};

/// The protocol state MinimalDistanceFrameType consults.
struct FrameTypeContext {
    bool issOrIdle = false;             // ProtocolState ISS or IDLE: only the ISS frame types are valid
    bool pending = false;               // objProtocol.Pending
    bool connected = false;             // objProtocol.Connected
    std::uint8_t sessionId = 0xFF;      // stcConnection.bytSessionID
    std::uint8_t pendingSessionId = 0;  // objProtocol.PendingSessionID
    std::uint8_t lastArqSessionId = 0;  // objProtocol.bytLastARQSessionID
    bool awaitingConAck = false;        // IRS waiting for the caller's ConAck: data types are not candidates
};

struct FrameTypeDecision {
    int frameType = -1;            // -1: no type close enough
    bool refreshesTuning = false;  // upstream records a good decode (narrow leader search for 20 s)
    // Connected (not pending): the mean of the two minimum distances, which
    // upstream averages into stcTuningStats; negative otherwise.
    double connectedDistance = -1;
    // For the debug log: the N of upstream's "[Frame Type OK]N" line for the
    // branch that accepted the type (0 when none did), and the closest type
    // and its distance for the first byte (D1), the second byte with this
    // session's ID (D2) and with the previous session's or 0xFF (D3).
    int rule = 0;
    std::array<int, 3> typeAtMin{};
    std::array<double, 3> minDistance{5, 5, 5};
};

/// MinimalDistanceFrameType on the 40 tone magnitudes of the frame type's 10
/// symbols, with the session ID Acquire4FSKFrameType picks for `context`.
/// Includes the classic fixes docs/PORTING.md lists as adopted.
[[nodiscard]] FrameTypeDecision minimalDistanceFrameType(std::span<const std::int32_t, 40> toneMags,
                                                         const FrameTypeContext& context);

/// The protocol state DecodeFrame consults.
struct DecodeContext {
    bool disc = true;    // ProtocolState DISC: PingAck and Ping are decoded only here
    bool listen = true;  // objProtocol.Listen: Ping is decoded only with LISTEN on
};

/// DecodeFrame's result: bytData plus what the control-frame decoders
/// return through their ByRef arguments.
struct DecodedFrame {
    bool ok = false;
    std::vector<std::uint8_t> data;  // bytData
    std::string caller, target;      // ConReq, Ping
    std::string callId, gridSquare;  // ID frame (grid as upstream formats it, "[FN31pr]")
    int timingMs = -1;               // ConAck
    int snDb = 0;                    // Ping, PingAck
    int quality = 0;                 // Ping, PingAck; DataACK/NAK (DecodeACKNAK)
    // DecodeFrame's intConstellationQuality: above 0 when the frame body was
    // demodulated with a quality (data frames), which upstream's debug log
    // then prints.
    int constellationQuality = 0;
};

/// Compute4FSKSN: S:N (3 kHz) of a 64-symbol 4FSK frame from its tone
/// magnitudes.  Leaves `snDb` unchanged for any other length.
void compute4FskSn(std::span<const std::int32_t> toneMags, int& snDb);

/// What Main.Update4FSKConstellation / UpdatePhaseConstellation plot (and
/// post with lblQuality): the symbols of the frame just demodulated and
/// the quality computed from them.
struct Constellation {
    Modulation modulation = Modulation::FSK4;
    std::vector<std::int32_t> toneMags;      // 4FSK: 4 magnitudes per symbol
    std::vector<std::int16_t> phases, mags;  // PSK/16QAM: milliradians, magnitudes (element 0 the reference)
    int quality = 0;
};

class Demodulator {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    /// `leaderTemplate` is Modulator's int50BaudTwoToneLeaderTemplate.
    explicit Demodulator(std::span<const std::int32_t, 240> leaderTemplate, ReceiveSettings settings = {},
                         Clock clock = {});

    ReceiveSettings& settings() noexcept { return settings_; }
    /// What the front end has counted for LogStats (assign {} to clear).
    ReceiveStats& stats() noexcept { return stats_; }
    [[nodiscard]] const ReceiveStats& stats() const noexcept { return stats_; }

    /// SearchFor2ToneLeader3.  On success returns true with offsetHz and
    /// snDb set and ptr unchanged; otherwise advances ptr (by a symbol or
    /// two) or leaves it where fewer than 1200 samples remain.  offsetHz is
    /// upstream's global dblOffsetHz and may change on a failed search too.
    bool searchForLeader(std::span<const std::int32_t> samples, int& ptr, double& offsetHz, int& snDb);

    /// MixNCOFilter: mixes samples[readPtr..] with the NCO at 3000 + offsetHz,
    /// filters it and appends it to filteredMixedSamples(); then empties
    /// `samples` and sets readPtr to 0.  An out-of-range readPtr empties
    /// them without mixing.
    void mixNcoFilter(std::vector<std::int32_t>& samples, int& readPtr, double offsetHz);

    /// InitializeMixedSamples (less the round-trip measurement the protocol
    /// takes from it).
    void initializeMixedSamples();
    /// ClearAllMixedSamples.
    void clearAllMixedSamples();

    /// Acquire2ToneLeaderSymbolFraming.
    bool acquireSymbolFraming();
    /// AcquireFrameSyncRSB.
    bool acquireFrameSync();
    /// Acquire4FSKFrameType: the frame type, -1 when no type is close enough,
    /// -2 when fewer than 10 symbols are buffered.  The caller sends
    /// "PENDING" to the host for types 0x31-0x38 and 0x3E, as upstream does
    /// here.
    int acquireFrameType(const FrameTypeContext& context, double offsetHz);

    /// DecodeFrame: demodulate and decode the frame body of `frameType` from
    /// the read pointer.  Updates lastReceivedFrameQuality() as upstream
    /// does.
    DecodedFrame decodeFrame(int frameType, const DecodeContext& context);

    /// LastGoodTypeDecode = Now - 30 s: the next leader search scans the
    /// whole tuning range.
    void forceCoarseSearch();

    [[nodiscard]] const std::vector<std::int32_t>& filteredMixedSamples() const noexcept { return filtered_; }
    [[nodiscard]] int mfsReadPtr() const noexcept { return mfsReadPtr_; }
    [[nodiscard]] int leaderReceivedMs() const noexcept { return leaderRcvdMs_; }
    [[nodiscard]] int lastReceivedFrameQuality() const noexcept { return lastRcvdFrameQuality_; }
    [[nodiscard]] int remoteLeaderMeasureMs() const noexcept { return rmtLeaderMeasureMs_; }
    [[nodiscard]] bool leaderDetected() const noexcept { return leaderDetected_; }
    /// The constellation upstream would have plotted since the last call,
    /// if any (the monitor feed's lblQuality and ConstellationPlot).
    std::optional<Constellation> takeConstellation() noexcept { return std::exchange(constellation_, std::nullopt); }
    /// Sets what the last frame left behind (quality, leader received,
    /// remote leader measured), for tests that feed the protocol decoded
    /// frames without audio.
    void setFrameMeasurements(int quality, int leaderMs, int rmtLeaderMs) noexcept {
        lastRcvdFrameQuality_ = quality;
        leaderRcvdMs_ = leaderMs;
        rmtLeaderMeasureMs_ = rmtLeaderMs;
    }
    [[nodiscard]] double offsetAtLastGoodDecode() const noexcept { return offsetLastGoodDecode_; }
    /// The last frame-type decision acquireFrameType made (for the debug
    /// log); std::nullopt when the frame type's symbols did not demodulate.
    [[nodiscard]] const std::optional<FrameTypeDecision>& lastFrameTypeDecision() const noexcept {
        return lastFrameTypeDecision_;
    }
    /// The last leader detected, as upstream's strDecodeCapture reports it:
    /// S:N in 3 kHz from the early (2 symbol) and full (5 symbol) measures,
    /// unrounded (dblSNdBPwrEarly - 20.8, dblSNdBPwr - 24.77).
    [[nodiscard]] double leaderSnEarlyDb() const noexcept { return leaderSnEarlyDb_; }
    [[nodiscard]] double leaderSnFullDb() const noexcept { return leaderSnFullDb_; }

private:
    using TimePoint = std::chrono::steady_clock::time_point;

    void fsMixFilter2000Hz(std::span<const std::int32_t> mixed);
    std::vector<std::int32_t> filter75Hz(int samplesToFilter);
    int envelopeCorrelator();
    bool demodFrameType4Fsk(int ptr, std::array<std::int32_t, 40>& toneMags) const;
    void advanceAfterMiss(int& ptr) const { ptr += settings_.slowCpu ? 480 : 240; }
    // fsk4Quality / phaseQuality, keeping the symbols for the monitor where
    // upstream plots them (not on its early returns).
    int plot4Fsk(std::span<const std::int32_t> toneMags);
    int plotPhase(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags, Modulation modulation);

    // 4FSK bodies (demodulator_fsk.cpp).
    bool demod1Car4Fsk(int ptr, int baud, int centerFreq, int numSymbols, std::vector<std::uint8_t>& data,
                       std::vector<std::int32_t>& toneMags);
    bool demod1Car4Fsk600(int ptr, int baud, int centerFreq, int numSymbols, std::vector<std::uint8_t>& data,
                          std::vector<std::int32_t>& toneMags);
    void track1Car4Fsk(int& ptr, int sampPerSymbol, int searchFreq, int baud, std::uint8_t symbol, int step) const;
    bool demodDecode4FskData(std::uint8_t frameType, std::vector<std::uint8_t>& data, int& quality);
    bool decode4Fsk600Data(std::uint8_t frameType, std::vector<std::uint8_t>& data, int& quality);
    bool decodeCallsignFrame(std::uint8_t frameType, std::vector<std::int32_t>& toneMags, std::string& first,
                             std::string& second, bool grid);
    bool decodeConAck(std::uint8_t frameType, int& timingMs);
    bool decodePingAck(std::uint8_t frameType, int& snDb, int& quality);

    // PSK and 16QAM bodies (demodulator_psk.cpp).
    struct PhaseSymbols {
        std::vector<std::int16_t> phases, mags;  // all carriers, carrier 0 first
        std::vector<std::int16_t> refMags;       // 16QAM: each carrier's reference magnitude
    };
    // Memory ARQ: DecodePSKData's and Decode16QAMData's Static locals.
    struct PhaseMemory {
        std::uint8_t pass = 0;
        std::array<std::vector<std::uint8_t>, 8> corrected;
        std::array<std::vector<std::int16_t>, 8> phaseAvg, magAvg;
        std::array<std::int32_t, 8> sumCounts{};
    };
    PhaseSymbols demodPhaseFrame(const FrameParameters& info, int& quality);
    bool demod1CarPhase(int ptr, int carFreq, int numSymbols, Modulation mod, std::vector<std::int16_t>& phases,
                        std::vector<std::int16_t>& mags, std::int16_t* refMag);
    int track1CarPsk(int& ptr, int carFreq, Modulation mod, double unfilteredPhase, bool init);
    bool decodePhaseData(std::uint8_t frameType, const FrameParameters& info, PhaseSymbols& symbols,
                         std::vector<std::uint8_t>& data, bool& threw);

    std::array<std::int32_t, 240> leaderTemplate_{};
    ReceiveSettings settings_;
    ReceiveStats stats_;
    Clock clock_;

    // Instance fields.
    std::vector<std::int32_t> filtered_;  // intFilteredMixedSamples
    std::array<std::int32_t, 120> priorMixed_{};
    int mfsReadPtr_ = 0;
    int leaderRcvdMs_ = 1000;
    int lastRcvdFrameQuality_ = 0;
    int rmtLeaderMeasureMs_ = 0;
    std::optional<Constellation> constellation_;
    bool leaderDetected_ = false;
    double ncoPhase_ = 0;  // never reset
    TimePoint lastGoodFrameTypeDecode_;
    TimePoint startRmtLeaderMeasure_;
    double offsetLastGoodDecode_ = 0;  // global dblOffsetLastGoodDecode
    std::optional<FrameTypeDecision> lastFrameTypeDecision_;
    double leaderSnEarlyDb_ = 0, leaderSnFullDb_ = 0;  // strDecodeCapture
    std::vector<double> hamming_;      // dblHammingWindow

    std::uint8_t lastDataFrameType_ = 0;  // bytLastDataFrameType, shared by all data decoders

    // Static locals (per instance in VB).
    double priorFineOffset_ = 1000;  // SearchFor2ToneLeader3
    std::array<std::uint8_t, 3> symHistory4Fsk_{};     // Demod1Car4FSK
    std::array<std::uint8_t, 3> symHistory4Fsk600_{};  // Demod1Car4FSK600bd
    struct Memory600 {                                 // Decode4FSK600bdData: blocks kept across repeats
        std::uint8_t pass = 0;
        std::array<std::vector<std::uint8_t>, 3> blocks;
    } mem600_;
    PhaseMemory pskMem_, qamMem_;
    std::vector<double> hanning_;  // GoertzelRealImagHanning's dblHanWin
    struct PskTracker {            // Track1CarPSK, shared by PSK and 16QAM
        double trackingPhase = 0, modFactor = 0, radiansPerSample = 0, phaseAtLastTrack = 0;
        std::int32_t countAtLastTrack = 0;
        double filteredPhaseOffset = 0;
    } pskTrack_;
    struct MixFilter {               // FSMixFilter2000Hz
        double zin = 0, zin1 = 0, zin2 = 0, zcomb = 0;
        std::array<double, 27> coef{}, zout0{}, zout1{}, zout2{};
    } mix_;
};

}  // namespace ardop::core
