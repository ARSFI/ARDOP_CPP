// Port of ARDOPprotocol.ProcessNewSamples and DiscardOldSamples (ARDOP_Win
// 1.0.2.9).  Status-window updates are left to the listener.

#include "ardop/core/frame_receiver.hpp"

#include <utility>

#include "ardop/core/frame_info.hpp"

namespace ardop::core {

FrameReceiver::FrameReceiver(Demodulator demodulator, int leaderLengthMs)
    : demod_(std::move(demodulator)), leaderLengthMs_(leaderLengthMs) {}

void FrameReceiver::discardOldSamples() {
    if (static_cast<int>(rcvd_.size()) - rptr_ <= 0)
        rcvd_.clear();
    else
        rcvd_.erase(rcvd_.begin(), rcvd_.begin() + rptr_);
    rptr_ = 0;
}

void FrameReceiver::restartSearch() {
    state_ = State::searchingForLeader;
    demod_.clearAllMixedSamples();
    discardOldSamples();
}

void FrameReceiver::reset() {
    state_ = State::searchingForLeader;
    demod_.clearAllMixedSamples();
    rcvd_.clear();
    rptr_ = 0;
}

void FrameReceiver::process(std::span<const std::int16_t> samples, Listener& listener) {
    rcvd_.insert(rcvd_.end(), samples.begin(), samples.end());
    if (listener.discardInput()) {
        discardOldSamples();
        return;
    }

    if (state_ == State::searchingForLeader) {
        // Search as long as 1200 samples are available.
        while (state_ == State::searchingForLeader && rptr_ + 1200 <= static_cast<int>(rcvd_.size())) {
            int snDb = 0;
            if (demod_.searchForLeader(rcvd_, rptr_, offsetHz_, snDb)) {
                listener.leaderDetected(offsetHz_, snDb);
                demod_.initializeMixedSamples();
                state_ = State::acquireSymbolSync;
            }
        }
        if (state_ == State::searchingForLeader) {
            discardOldSamples();
            return;
        }
    }

    if (state_ == State::acquireSymbolSync) {
        demod_.mixNcoFilter(rcvd_, rptr_, offsetHz_);  // mixing consumes all received samples
        if (static_cast<int>(demod_.filteredMixedSamples().size()) - demod_.mfsReadPtr() > 720) {
            const bool found = demod_.acquireSymbolFraming();
            listener.symbolSync(found);
            if (found) {
                state_ = State::acquireFrameSync;
            } else {
                discardOldSamples();
                demod_.clearAllMixedSamples();
                state_ = State::searchingForLeader;
                return;
            }
        }
    }

    if (state_ == State::acquireFrameSync) {
        demod_.mixNcoFilter(rcvd_, rptr_, offsetHz_);
        if (demod_.acquireFrameSync()) {
            listener.frameSync();
            state_ = State::acquireFrameType;
        } else if (demod_.mfsReadPtr() > 24 * leaderLengthMs_) {  // no frame sync within 2 x our leader length
            listener.frameSyncTimeout();
            discardOldSamples();
            demod_.clearAllMixedSamples();
            state_ = State::searchingForLeader;
        }
    }

    if (state_ == State::acquireFrameType) {
        demod_.mixNcoFilter(rcvd_, rptr_, offsetHz_);
        frameType_ = demod_.acquireFrameType(listener.frameTypeContext(), offsetHz_);
        if (frameType_ == -2) return;  // insufficient samples
        listener.frameTypeDetected(frameType_);
        if (frameType_ == -1) {  // poor decode quality (large decode distance)
            restartSearch();
        } else {
            samplesToComplete_ = samplesToComplete(static_cast<std::uint8_t>(frameType_));
            state_ = State::acquireFrame;
        }
    }

    if (state_ == State::acquireFrame) {
        demod_.mixNcoFilter(rcvd_, rptr_, offsetHz_);
        if (static_cast<int>(demod_.filteredMixedSamples().size()) - demod_.mfsReadPtr() >=
            samplesToComplete_ + 240) {
            if (listener.beforeDecode(frameType_)) {
                const auto frame = demod_.decodeFrame(frameType_, listener.decodeContext());
                listener.frameReceived(frameType_, frame);
            }
            restartSearch();
        }
    }
}

}  // namespace ardop::core
