// ModemTestPeer: the Modem's private parts the tests reach (the timer
// handlers, the ARQ engine's entry points and fields).  One definition for
// the whole test executable.
#pragma once

#include <string>
#include <utility>

#include "ardop/protocol/modem.hpp"

namespace ardop::protocol {

struct ModemTestPeer {
    Modem& m;
    void startSendTimeout() { m.sendTimeout_.start(m.now()); }
    void startIrsPendingTimeout() { m.irsPendingTimeout_.start(m.now()); }
    void startFinalId(std::string call) {
        m.finalIdCallsign_ = std::move(call);
        m.finalId_.stop();
        m.finalId_.start(m.now());
    }
    void setLocalCallsign(std::string call) { m.connection_.localCallsign = std::move(call); }
    void setConnected(TimePoint lastTrip) {
        m.arqConnected_ = true;
        m.timeoutTrip_ = lastTrip;
    }
    void setArq(ArqSubState s, bool repeat) {
        m.arqState_ = s;
        m.enbArqRpt_ = repeat;
    }
    bool sendTimeoutRunning() const { return m.sendTimeout_.enabled(); }
    void setTimeoutTriggered(bool on) { m.timeoutTriggered_ = on; }
    /// FrameReceiver::Listener::beforeDecode: false when the frame is
    /// answered from its type alone.
    bool beforeDecode(int frameType) { return m.beforeDecode(frameType); }

    // The ARQ engine, driven directly (as ardopwin-harness arq-script drives
    // ARDOP_Win): ProcessRcvdARQFrame, GetNextFrame, IRSNegotiateBW.
    void processRcvdArqFrame(int frameType, const core::DecodedFrame& frame) { m.processRcvdArqFrame(frameType, frame); }
    bool getNextFrame() { return m.getNextFrame(); }
    int irsNegotiateBw(int conReqType) { return m.irsNegotiateBw(conReqType); }
    void setSessionBw(int hz) { m.connection_.sessionBw = hz; }
    bool arqRepeat() const { return m.enbArqRpt_; }
    bool arqDisconnect() const { return m.arqDisconnect_; }
    int rmtLeaderMeas() const { return m.rmtLeaderMeas_; }
};

}  // namespace ardop::protocol
