// ARDOPprotocol.ProcessNewSamples (ARDOP_Win 1.0.2.9): the receive state
// machine that takes captured audio through leader search, symbol and frame
// sync, the frame type and the frame body.
//
// The DSP is all here; what upstream decides from protocol state (FECSend
// discards input, ARQ intercepts a buffered frame for BREAK or disconnect
// handling, FEC/ARQ dispatch of the decoded frame) goes through a Listener,
// which the protocol layer implements.  The listener is also how tests
// observe each stage (tests/receive_trace_tests.cpp).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "ardop/core/demodulator.hpp"

namespace ardop::core {

class FrameReceiver {
public:
    enum class State { searchingForLeader, acquireSymbolSync, acquireFrameSync, acquireFrameType, acquireFrame };

    /// Hooks into the protocol layer.  Every default is what an unconnected
    /// FEC receiver does.
    class Listener {
    public:
        virtual ~Listener() = default;
        /// ProtocolState FECSend: received audio is thrown away.
        virtual bool discardInput() { return false; }
        /// The protocol state Acquire4FSKFrameType consults.
        virtual FrameTypeContext frameTypeContext() { return {}; }
        /// The protocol state DecodeFrame consults.
        virtual DecodeContext decodeContext() { return {}; }

        virtual void leaderDetected(double /*offsetHz*/, int /*snDb*/) {}
        virtual void symbolSync(bool /*found*/) {}
        virtual void frameSync() {}
        virtual void frameSyncTimeout() {}
        /// After Acquire4FSKFrameType: a frame type, or -1 for none (the
        /// receiver goes back to searching).  Upstream sends PENDING and
        /// enters FECRcv from here.
        virtual void frameTypeDetected(int /*frameType*/) {}
        /// The whole frame is buffered.  Return false to drop it undecoded
        /// (upstream's IRS disconnect check and BREAK handling).
        virtual bool beforeDecode(int /*frameType*/) { return true; }
        /// DecodeFrame's result, decoded or not.
        virtual void frameReceived(int /*frameType*/, const DecodedFrame& /*frame*/) {}
    };

    /// `leaderLengthMs` is MCB.LeaderLength: frame sync is abandoned after
    /// twice that much filtered audio.
    explicit FrameReceiver(Demodulator demodulator, int leaderLengthMs = 240);

    /// One capture block (upstream: 1024 samples at 12 kHz).
    void process(std::span<const std::int16_t> samples, Listener& listener);

    /// Back to leader search, dropping buffered audio.
    void reset();
    /// State = SearchingForLeader only: buffered audio is searched from the
    /// read pointer (the LISTEN FALSE path).
    void searchForLeader() noexcept { state_ = State::searchingForLeader; }

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] Demodulator& demodulator() noexcept { return demod_; }
    [[nodiscard]] const Demodulator& demodulator() const noexcept { return demod_; }
    [[nodiscard]] double offsetHz() const noexcept { return offsetHz_; }
    /// intRcvdSamplesRPtr: where in the buffered audio the leader search is.
    [[nodiscard]] int readPointer() const noexcept { return rptr_; }
    [[nodiscard]] int leaderLengthMs() const noexcept { return leaderLengthMs_; }
    void setLeaderLengthMs(int ms) noexcept { leaderLengthMs_ = ms; }

private:
    void discardOldSamples();
    void restartSearch();  // State = SearchingForLeader, ClearAllMixedSamples, DiscardOldSamples

    Demodulator demod_;
    int leaderLengthMs_;
    State state_ = State::searchingForLeader;
    std::vector<std::int32_t> rcvd_;  // intRcvdSamples
    int rptr_ = 0;                    // intRcvdSamplesRPtr
    double offsetHz_ = 0;             // dblOffsetHz
    int frameType_ = -1;              // intFrameType
    int samplesToComplete_ = 0;       // intSamplesToCompleteFrame
};

}  // namespace ardop::core
