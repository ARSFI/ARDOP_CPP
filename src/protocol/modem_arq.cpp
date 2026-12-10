// The ARQ engine: ARDOPprotocol.vb's ProcessRcvdARQFrame, SendData,
// IRSNegotiateBW, SendARQConnectRequest, GetNextARQFrame,
// CancelPendingARQConnection, CalculateOptimumLeader, GetNextFrameData,
// ComputeQualityAvg, Gearshift_9, CheckForDisconnect, Send10MinID and Break,
// with ProcessNewSamples' ARQ intercepts before a decode (ARDOP_Win 1.0.2.9,
// plus the classic fixes docs/PORTING.md lists as adopted).
//
// Form status (queTNCStatus) and statistics (stcTuningStats, LogStats) are
// elsewhere; the debug log lines are upstream's (Modem::setDebugLog).

#include <algorithm>
#include <optional>
#include <string>

#include "ardop/core/callsign.hpp"
#include "ardop/core/crc.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/vb.hpp"
#include "ardop/protocol/modem.hpp"
#include "text.hpp"

namespace ardop::protocol {

using namespace std::chrono_literals;

namespace {

double msBetween(TimePoint later, TimePoint earlier) {
    return std::chrono::duration<double, std::milli>(later - earlier).count();
}

int sessionBandwidth(int conAckType) {
    switch (conAckType) {
        case 0x39: return 200;
        case 0x3A: return 500;
        case 0x3B: return 1000;
        case 0x3C: return 2000;
        default: return 0;
    }
}

/// GetNextFrameData's mode name: the frame name less its ".E"/".O".
std::string modeName(std::uint8_t frameType) {
    const std::string name(core::frameName(frameType));
    return name.size() >= 2 ? name.substr(0, name.size() - 2) : name;
}

/// EncodeConACKwTiming's strLastWavStream: "ConAck500_310 ms" (the timing
/// byte times 10).
std::string conAckLabel(const std::optional<core::EncodedFrame>& encoded) {
    if (!encoded || encoded->size() < 3) return {};
    return std::string(core::frameName((*encoded)[0])) + "_" + std::to_string(10 * (*encoded)[2]) + " ms";
}

}  // namespace

// ---------------------------------------------------------------- frames out

void Modem::sendControl(std::uint8_t frameType, std::uint8_t sessionId, int leaderMs, int delayMs) {
    const auto encoded = core::encodeControl(frameType, sessionId);
    sendFrame(modulate4Fsk(encoded, leaderMs), core::frameName(frameType), delayMs);
}

void Modem::sendAck(int quality, int leaderMs, int delayMs) {
    const auto encoded = core::encodeDataAck(quality, connection_.sessionId);
    sendFrame(modulate4Fsk(encoded, leaderMs), "DataACK_Q" + std::to_string(quality), delayMs);  // strLastWavStream
}

void Modem::sendEndId(int leaderMs) {
    // END received: identify (protocol rule 4.0) before going to DISC.
    if (!core::isValidCallsignSyntax(connection_.localCallsign)) return;
    const auto encoded = core::encodeIdFrame(connection_.localCallsign, settings_.gridSquare);
    lastFecIdSent_ = now();
    sendFrame(modulate4Fsk(encoded, leaderMs), idFrameName(connection_.localCallsign), kArqDefaultDlyMs);
}

void Modem::endSessionOnDisc() {
    // DISC received in a session: report, answer END, go to DISC.
    logStatsIfAccumulating();
    host_.command("DISCONNECTED");
    host_.command("STATUS ARQ CONNECTION ENDED WITH " + connection_.remoteCallsign);
    sendControl(0x2C, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);
    lastArqSessionId_ = connection_.sessionId;  // to answer a repeated DISC from DISC
}

// ---------------------------------------------------------------- host side

bool Modem::sendArqConnectRequest(std::string_view myCall, std::string_view targetCall) {
    initializeConnection();
    rmtLeaderMeas_ = 0;
    connection_.remoteCallsign = text::upper(text::trim(targetCall));
    connection_.localCallsign = text::upper(text::trim(myCall));
    finalIdCallsign_ = connection_.localCallsign;
    const auto encoded = core::encodeConRequest(myCall, targetCall, text::upper(settings_.arqBandwidth));
    if (!encoded || encoded->empty()) return false;
    const auto samples = modulate4Fsk(encoded, settings_.leaderLength);
    abort_ = false;
    timeoutTrip_ = now();
    setProtocolState(ProtocolState::iss);
    arqState_ = ArqSubState::issConReq;
    pending_ = true;
    arqConnected_ = false;
    frameRepeatInterval_ = 2000;
    createWaveStream(samples);  // made with session ID 0xFF
    sendFrame(samples,
              std::string(core::frameName((*encoded)[0])) + "_" + connection_.localCallsign + ">" +
                  text::upper(text::trim(targetCall)),
              kArqDefaultDlyMs);
    repeatCount_ = 1;
    connection_.sessionId = core::generateSessionId(myCall, targetCall);  // to receive the ConAck
    debug("[GenerateSessionID] Caller=" + std::string(myCall) + ",  Target=" + std::string(targetCall) + " ID= H" +
          text::hex(connection_.sessionId));
    pendingSessionId_ = connection_.sessionId;
    debug("[SendARQConnectRequest] strMycall=" + std::string(myCall) + "  strTargetCall=" + std::string(targetCall) +
          "  bytPendnigSessionID=" + text::hex(pendingSessionId_));
    post(monitor::Activity{"Calling " + std::string(targetCall)});
    return true;
}

void Modem::breakCommand() {
    if (state_ != ProtocolState::irs) {  // ignored outside IRS
        debug("[ARDOPprotocol.Break] BREAK command received in Prototocol state=" + std::string(displayName(state_)) +
              ", ARQState=" + std::string(displayName(arqState_)) + ", Command ignored");
        return;
    }
    debug(std::string("[ARDOPprotocol.Break] BREAK command received with AutoBreak=").append(text::boolText(settings_.autoBreak)));
    breakCmd_ = true;
}

bool Modem::disconnect() {
    if (state_ != ProtocolState::idle && state_ != ProtocolState::irs && state_ != ProtocolState::iss &&
        state_ != ProtocolState::irsToIss)
        return false;  // "DISCONNECT IGNORED"
    arqDisconnect_ = true;
    return true;
}

// ---------------------------------------------------------------- receive

bool Modem::beforeDecode(int frameType) {
    if (state_ == ProtocolState::irs && arqState_ == ArqSubState::irsData && checkForDisconnect()) {
        debug("[ARDOPprotocol.ProcessNewSamples] Skip Data Decoding when CheckForDisconnect and ProtcolState=IRS");
        return false;  // a host DISCONNECT: no need to decode
    }
    if (breakCmd_ && state_ == ProtocolState::irs && arqState_ == ArqSubState::irsData &&
        frameType != lastAckedDataFrameType_) {
        // Protocol rule 3.4: BREAK at once, without decoding the frame.
        // Adopted fix (1.0.3.x): 1.0.2.9 sent the BREAK but stayed in IRS
        // with the frame still buffered, so it sent BREAK again on every
        // capture block and never entered IRStoISS.
        debug("[ARDOPprotocol.ProcessNewSamples]  " + std::to_string(queue_.queued()) + " bytes to send in ProtocolState:" +
              std::string(displayName(state_)) + " : Send BREAK,  New protocol state=IRStoISS (Rule 3.3)");
        sendControl(0x23, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);
        frameRepeatInterval_ = computeInterFrameInterval(1000 + vb::cint(rnd_.uniform() * 2000));
        setProtocolState(ProtocolState::irsToIss);
        host_.command("STATUS QUEUE BREAK new Protocol State IRStoISS @ " + timestampEx());
        enbArqRpt_ = true;  // repeat until the changeover
        debug("[ARDOPprotocol.ProcessNewSamples] Skip Data Decoding when blnBREAKCmd and ProtcolState=IRS");
        breakCmd_ = false;
        return false;
    }
    // IRStoISS, before any decode (ProcessNewSamples): nothing is accepted
    // here, so a data frame is answered from its type alone, and an ACK
    // makes this station the ISS.  Decoding the data frame would put its
    // carriers in the memory ARQ, where they would complete the next frame
    // of that type after the turnover (review 2026-12-07 I1).  Upstream
    // does this whatever the protocol mode and blnTimeoutTriggered.
    if (state_ == ProtocolState::irsToIss && irsToIssFrame(frameType, true)) return false;
    return true;
}

bool Modem::irsToIssFrame(int frameType, bool beforeDecode) {
    if (frameType >= 0 && core::isDataFrame(static_cast<std::uint8_t>(frameType))) {
        // Answer any data frame with BREAK; nothing is accepted here.
        debug(beforeDecode ? "[ARDOPprotocol.ProcessNewSamples] Skip Data Decoding when ProtcolState=IRStoISS, Answer with BREAK"
                           : "***[ARDOPprotocol.ProcessRcvdARQFrame]  Protocol state IRStoISS Send BREAK");
        sendControl(0x23, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);
        frameRepeatInterval_ = computeInterFrameInterval(1000 + vb::cint(rnd_.uniform() * 2000));
        enbArqRpt_ = true;
        return true;
    }
    if (frameType >= 0xE0) {  // ACK: become the ISS
        debug(std::string(beforeDecode ? "[ARDOPprotocol.ProcessNewSamples]" : "***[ARDOPprotocol.ProcessRcvdARQFrame]") +
              " ProtocolState=IRStoISS, substate =" + std::string(displayName(arqState_)) +
              "  ACK received. Cease BREAKS, NewProtocolState=ISS, substate ISSData");
        enbArqRpt_ = false;
        lastArqDataFrameToHost_ = -1;
        if (currentFrameType_ == 0) {
            debug(beforeDecode ? "[ARDOPprotocol.ProcessRcvdARQ, ProtocolState=IRStoISS, Initializing GetNextFrameData"
                               : "***[ARDOPprotocol.ProcessRcvdARQFrame], ProtocolState=IRStoISS, Initializing GetNextFrameData");
            initializeFrameData();
        }
        setProtocolState(ProtocolState::iss);
        ++linkTurnovers_;
        arqState_ = ArqSubState::issData;
        sendData(false);
        return true;
    }
    return false;
}

void Modem::leaderDetected(double offsetHz, int snDb) {
    post(monitor::Leader{offsetHz, snDb});  // lblOffset
    const auto t = now();
    lastLeaderDetect_ = t;  // dttLastLeaderDetect
    // InitializeMixedSamples: PTT release to this leader.
    arqRtMeasuredMs_ = vb::cint(std::min(2000.0, msBetween(t, startRtMeasure_)));
}

bool Modem::isCallToMe(std::string_view caller, std::string_view target, std::uint8_t& replySessionId) const {
    if (!isCallToMe(target)) return false;
    replySessionId = core::generateSessionId(caller, target);
    debug("[GenerateSessionID] Caller=" + std::string(caller) + ",  Target=" + std::string(target) + " ID= H" +
          text::hex(replySessionId));
    return true;
}

void Modem::processRcvdArqFrame(int frameType, const core::DecodedFrame& frame) {
    const bool ok = frame.ok;
    const auto& demod = receiver_.demodulator();
    const bool data = frameType >= 0 && core::isDataFrame(static_cast<std::uint8_t>(frameType));
    const bool conReq = frameType >= 0x31 && frameType <= 0x38;
    const bool conAck = frameType >= 0x39 && frameType <= 0x3C;

    switch (state_) {
        case ProtocolState::disc: {
            if (ok && frameType == 0x29) {
                // A DISC from the last session (its station missed our END):
                // END again with that session's ID (protocol rule 1.5).
                debug("[ARDOPprotocol.ProcessRcvdARQFrame]  DISC frame received in ProtocolState DISC, Send END with SessionID=" +
                      text::hex(lastArqSessionId_) + " Stay in DISC state");
                sendControl(0x2C, lastArqSessionId_, settings_.leaderLength, kArqDefaultDlyMs);
                finalId_.stop();
                finalId_.start(now());
                enbArqRpt_ = false;
                return;
            }
            if (!ok || !listen_) return;
            if (frameType == 0x3E) {
                processPingFrame(frame);
                return;
            }
            if (conReq) {
                conReqCaller_ = frame.caller;  // the Static strCallsigns
                conReqTarget_ = frame.target;
                if (isCallToMe(frame.caller, frame.target, pendingSessionId_)) {  // protocol rules 1.2, 1.3
                    // Busy blocking: the leader of this frame should be what
                    // last tripped the busy detector; a busy channel before it
                    // (less than 600 ms clear) rejects the call.
                    const bool leaderTrippedBusy = msBetween(lastLeaderDetect_, busy_.lastBusyTrip()) < 300;
                    if (settings_.busyBlock &&
                        ((leaderTrippedBusy && msBetween(busy_.lastBusyClear(), busy_.priorLastBusyTrip()) < 600) ||
                         (!leaderTrippedBusy && msBetween(busy_.lastBusyClear(), busy_.lastBusyTrip()) < 600))) {
                        // Upstream adds the prior busy trip, busy clear and
                        // leader times of day; these are monotonic clock
                        // times here, so the intervals are given instead.
                        if (debugging())
                            debug(std::string("[ProcessRcvdARQFrame] Con Req Blocked by BUSY! LeaderTrippedBusy=")
                                      .append(text::boolText(leaderTrippedBusy)) +
                                  ", Last Busy Clear - Prior Last Busy Trip=" +
                                  std::to_string(vb::cint(msBetween(busy_.lastBusyClear(), busy_.priorLastBusyTrip()))) +
                                  " ms,  Last Busy Clear - Last Busy Trip=" +
                                  std::to_string(vb::cint(msBetween(busy_.lastBusyClear(), busy_.lastBusyTrip()))) + " ms");
                        busy_.clear();  // so the frame and hold time do not keep it busy
                        const auto encoded = core::encodeControl(0x2D, pendingSessionId_);
                        enbArqRpt_ = false;
                        sendFrame(modulate4Fsk(encoded, settings_.leaderLength), core::frameName(0x2D),
                                  kArqDefaultDlyMs);  // ConRejBusy; stay in DISC
                        host_.command("REJECTEDBUSY " + conReqCaller_);
                        host_.command("STATUS ARQ CONNECTION REQUEST FROM " + conReqCaller_ +
                                      " REJECTED, CHANNEL BUSY.");
                        return;
                    }
                    initializeConnection();
                    debug("[ProcessRcvdARQFrame]1 strCallsigns(0)=" + conReqCaller_ + "  strCallsigns(1)=" + conReqTarget_ +
                          "  bytPendnigSessionID=" + text::hex(pendingSessionId_));
                    const int reply = irsNegotiateBw(frameType);
                    if (reply != 0x2E) {
                        host_.command("TARGET " + conReqTarget_);
                        pending_ = true;
                        irsPendingTimeout_.start(now());  // auto abort from pending
                        timeoutTrip_ = now();
                        setProtocolState(ProtocolState::irs);
                        arqState_ = ArqSubState::irsConAck;
                        lastArqDataFrameToHost_ = -1;
                        connection_.remoteCallsign = conReqCaller_;
                        connection_.localCallsign = conReqTarget_;
                        finalIdCallsign_ = connection_.localCallsign;
                        avgQuality_ = 0;
                        connection_.receivedLeaderLen = demod.leaderReceivedMs();
                        const auto encoded = core::encodeConAckWithTiming(static_cast<std::uint8_t>(reply),
                                                                          demod.leaderReceivedMs(), pendingSessionId_);
                        sendFrame(modulate4Fsk(encoded, settings_.leaderLength), conAckLabel(encoded), kArqDefaultDlyMs);
                    } else {
                        const auto encoded = core::encodeControl(0x2E, pendingSessionId_);
                        sendFrame(modulate4Fsk(encoded, settings_.leaderLength), core::frameName(0x2E),
                                  kArqDefaultDlyMs);
                        host_.command("REJECTEDBW " + conReqCaller_);
                        host_.command("STATUS ARQ CONNECTION FROM " + conReqCaller_ +
                                      " REJECTED, INCOMPATIBLE BANDWIDTHS.");
                    }
                } else {
                    host_.command("CANCELPENDING");
                    if (monitor_) processUnconnectedConReqFrame(frameType, frame);
                }
                enbArqRpt_ = false;
            } else if (monitor_) {  // ARQ mode shows unconnected traffic like FEC
                if (frameType == 0x30)
                    addTagToDataAndSendToHost(frame.data, "IDF");
                else if (data)
                    processRcvdFecDataFrame(frameType, frame.data, ok);
            }
            return;
        }

        case ProtocolState::irs:
            if (arqState_ == ArqSubState::irsConAck) {
                if (!ok) return;
                if (conReq) {
                    // The ISS missed our ConAck and called again.
                    if (!listen_) return;
                    conReqCaller_ = frame.caller;
                    conReqTarget_ = frame.target;
                    if (!isCallToMe(frame.caller, frame.target, pendingSessionId_)) {  // another call
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Call to another target while in ProtocolState.IRS, "
                              "ARQSubStates.IRSConAck...Ignore");
                        return;
                    }
                    debug("[ProcessRcvdARQFrame]2 strCallsigns(0)=" + conReqCaller_ + "  strCallsigns(1)=" + conReqTarget_ +
                          "  bytPendnigSessionID=" + text::hex(pendingSessionId_));
                    rmtLeaderMeas_ = 0;
                    const int reply = irsNegotiateBw(frameType);
                    if (reply != 0x2E) {
                        setProtocolState(ProtocolState::irs);
                        arqState_ = ArqSubState::irsConAck;
                        lastArqDataFrameToHost_ = -1;
                        initializeConnection();  // clears the session bandwidth just negotiated (PORTING.md)
                        timeoutTrip_ = now();
                        irsPendingTimeout_.stop();  // restart the pending timer on each ConReq to me
                        irsPendingTimeout_.start(now());
                        connection_.remoteCallsign = conReqCaller_;
                        connection_.localCallsign = conReqTarget_;
                        finalIdCallsign_ = connection_.localCallsign;
                        connection_.receivedLeaderLen = demod.leaderReceivedMs();
                        const auto encoded = core::encodeConAckWithTiming(static_cast<std::uint8_t>(reply),
                                                                          demod.leaderReceivedMs(), pendingSessionId_);
                        // No delay, so the ISS can measure its TX>RX delay.
                        sendFrame(modulate4Fsk(encoded, settings_.leaderLength), conAckLabel(encoded), 0);
                    } else {
                        debug("[ProcessRcvdARQFrame] Incompatible bandwidth connect request. Frame type: " +
                              std::string(core::frameName(static_cast<std::uint8_t>(frameType))) +
                              "   MCB.ARQBandwidth:  " + settings_.arqBandwidth);
                        const auto encoded = core::encodeControl(0x2E, pendingSessionId_);
                        sendFrame(modulate4Fsk(encoded, settings_.leaderLength), core::frameName(0x2E),
                                  kArqDefaultDlyMs);
                        host_.command("REJECTEDBW " + conReqCaller_);
                        host_.command("STATUS ARQ CONNECTION FROM " + conReqCaller_ +
                                      " REJECTED, INCOMPATIBLE BANDWIDTHS.");
                    }
                } else if (conAck) {
                    // The ISS confirms the bandwidth and reports the leader it received.
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] IRS Measured RoundTrip = " + std::to_string(arqRtMeasuredMs_) +
                          " ms");
                    if (connection_.measuredRtMs == 0) connection_.measuredRtMs = arqRtMeasuredMs_;
                    connection_.sessionBw = sessionBandwidth(frameType);
                    calculateOptimumLeader(frame.timingMs, settings_.leaderLength);
                    connection_.sessionId = pendingSessionId_;  // the session ID from now on
                    // Adopted fix (2026-10-10): set up the data modes before
                    // queuing the ACK; initialising clears the pending frame,
                    // so 1.0.2.9 cancelled its own ACK and the ISS had to
                    // repeat its ConAck.
                    initializeFrameData();
                    sendAck(demod.lastReceivedFrameQuality(), connection_.calcLeader, kArqDefaultDlyMs);
                    arqConnected_ = true;
                    pending_ = false;
                    irsPendingTimeout_.stop();
                    post(monitor::Activity{"Connected " + connection_.remoteCallsign});  // mnuBusy
                    host_.command("CONNECTED " + connection_.remoteCallsign + " " + std::to_string(connection_.sessionBw));
                    host_.command("STATUS ARQ CONNECTION FROM " + conReqCaller_ +
                                  ": SESSION BW = " + std::to_string(connection_.sessionBw) + " HZ");
                    timeoutTrip_ = now();
                    arqState_ = ArqSubState::irsData;
                    lastArqDataFrameToHost_ = -1;
                    nakCtr_ = 0;
                    ackCtr_ = 0;
                }
                enbArqRpt_ = false;
                return;
            }
            if (arqState_ == ArqSubState::irsData || arqState_ == ArqSubState::irsFromIss) {
                if (ok && conAck) {
                    // The ISS missed our ACK and repeated its ConAck.
                    connection_.sessionBw = sessionBandwidth(frameType);
                    sendAck(demod.lastReceivedFrameQuality(), connection_.calcLeader, kArqDefaultDlyMs);
                    timeoutTrip_ = now();
                    return;
                }
                if (ok && frameType == 0x29) {  // DISC from the ISS (protocol rule 1.5)
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  DISC frame received in ProtocolState IRS, IRSData...going to DISC state");
                    endSessionOnDisc();
                    queue_.clear();
                    finalId_.stop();
                    finalId_.start(now());
                    discRepeating_ = false;
                    setProtocolState(ProtocolState::disc);
                    enbArqRpt_ = false;
                    return;
                }
                if (ok && frameType == 0x2C) {  // END from the ISS
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  END frame received in ProtocolState IRS, IRSData...going to DISC state");
                    logStatsIfAccumulating();
                    host_.command("DISCONNECTED");
                    host_.command("STATUS ARQ CONNECTION ENDED WITH " + connection_.remoteCallsign);
                    discRepeating_ = false;
                    queue_.clear();
                    sendEndId(0);
                    setProtocolState(ProtocolState::disc);
                    enbArqRpt_ = false;
                    return;
                }
                if (frameType == 0x23) {
                    // BREAK from a new IRS that missed our ACK and is still
                    // in IRStoISS: the ACK lets it complete the changeover.
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  Break received in ProtocolState " + std::string(displayName(state_)) +
                          ", substate: " + std::string(displayName(arqState_)));
                    enbArqRpt_ = false;
                    sendAck(100, connection_.calcLeader, kArqDefaultDlyMs);
                    timeoutTrip_ = now();
                    return;
                }
                if (frameType == 0x24) {  // IDLE
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  IDLE received in ProtocolState " + std::string(displayName(state_)) +
                          ", substate: " + std::string(displayName(arqState_)));
                    enbArqRpt_ = false;
                    if ((settings_.autoBreak && queue_.queued() > 0) || breakCmd_) {
                        // Data to send (or BREAK): safe to BREAK now (rule 3.3).
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame]  " + std::to_string(queue_.queued()) +
                              " bytes to send in ProtocolState:" + std::string(displayName(state_)) +
                              " : Send BREAK,  New protocol state=IRStoISS (Rule 3.3)");
                        sendControl(0x23, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);
                        frameRepeatInterval_ = computeInterFrameInterval(1000 + vb::cint(rnd_.uniform() * 2000));
                        setProtocolState(ProtocolState::irsToIss);
                        host_.command("STATUS QUEUE BREAK new Protocol State IRStoISS @ " + timestampEx());
                        enbArqRpt_ = true;  // repeat until the changeover
                        breakCmd_ = false;
                    } else {
                        sendAck(100, connection_.calcLeader, kArqDefaultDlyMs);  // keep the ISS's IDLE in step
                        timeoutTrip_ = now();
                        enbArqRpt_ = false;
                    }
                    return;
                }
                if (checkForDisconnect()) return;  // host DISCONNECT
                if (ok && data) {
                    if (rmtLeaderMeas_ == 0) {
                        rmtLeaderMeas_ = demod.remoteLeaderMeasureMs();
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] IRS (receiving data) RmtLeaderMeas=" +
                              std::to_string(rmtLeaderMeas_) + " ms");
                    }
                    if (arqState_ == ArqSubState::irsData && breakCmd_ && frameType != lastAckedDataFrameType_) {
                        // Rule 3.4 (a BREAK that arrived while decoding):
                        // BREAK before passing on data the ISS has not seen ACKed.
                        timeoutTrip_ = now();
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Data Frame Rcvd in ProtocolState=IRSData with blnBREAKCmd "
                              "set. Send BREAK with Repeat and set ProtocolState=IRStoISS (Rule 3.4)");
                        sendControl(0x23, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);
                        frameRepeatInterval_ = computeInterFrameInterval(1000 + vb::cint(rnd_.uniform() * 2000));
                        enbArqRpt_ = true;
                        breakCmd_ = false;
                        setProtocolState(ProtocolState::irsToIss);
                        return;
                    }
                    if (frameType != lastArqDataFrameToHost_) {  // not a repeat the ISS sent for a missed ACK
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Add ARQ Tag to data and send to Host", DebugGate::commandTrace);
                        addTagToDataAndSendToHost(frame.data, "ARQ");
                        lastArqDataFrameToHost_ = frameType;
                        timeoutTrip_ = now();
                    }
                    if (arqState_ == ArqSubState::irsFromIss) {
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Data Rcvd in ProtocolState=IRSData, Substate IRSfromISS Go to "
                              "Substate IRSData");
                        arqState_ = ArqSubState::irsData;  // changeover complete; this IRS may now BREAK (rule 3.5)
                    }
                    sendAck(demod.lastReceivedFrameQuality(), connection_.calcLeader, kArqDefaultDlyMs);
                    enbArqRpt_ = false;
                    lastAckedDataFrameType_ = frameType;
                    return;
                }
                if (!ok && frameType == lastAckedDataFrameType_) {
                    // A frame already ACKed (and passed to the host) that no
                    // longer decodes: ACK it again so the ISS moves on.
                    sendAck(demod.lastReceivedFrameQuality(), connection_.calcLeader, kArqDefaultDlyMs);
                    enbArqRpt_ = false;
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] Data Decode Failed but Frame Type matched last ACKed. Send ACK, "
                          "data already passed to host. ");
                } else if (!ok && data) {
                    if (arqState_ == ArqSubState::irsFromIss) {
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Data Frame Type Rcvd in ProtocolState=IRSData, Substate "
                              "IRSfromISS Go to Substate IRSData");
                        arqState_ = ArqSubState::irsData;
                    }
                    const auto encoded = core::encodeDataNak(demod.lastReceivedFrameQuality(), connection_.sessionId);
                    sendFrame(modulate4Fsk(encoded, connection_.calcLeader),
                              "DataNAK_Q" + std::to_string(demod.lastReceivedFrameQuality()), kArqDefaultDlyMs);
                    enbArqRpt_ = false;
                }
                return;
            }
            return;

        case ProtocolState::irsToIss:
            // Normally answered in beforeDecode, undecoded, as upstream's
            // ProcessNewSamples does ("normally this state would not be
            // reached"); ProcessRcvdARQFrame keeps the same branches.
            irsToIssFrame(frameType, false);
            return;

        case ProtocolState::idle:  // the ISS has nothing to send and waits for a BREAK
            if (!ok) return;
            if (checkForDisconnect()) {
                debug("[ARDOPprotocol.ProcessRcvdARQFrame] Check for Disconnect = True, DISC frame sent");
                return;
            }
            if (frameType == 0x23) {  // BREAK: become the IRS (rule 3.6)
                timeoutTrip_ = now();
                enbArqRpt_ = false;
                sendAck(100, connection_.calcLeader, kArqDefaultDlyMs);
                debug("[ARDOPprotocol.ProcessRcvdARQFrame] BREAK Rcvd from IDLE, Go to IRS, Substate IRSfromISS");
                host_.command("STATUS BREAK received from Protocol State IDLE, new state IRS @ " + timestampEx());
                setProtocolState(ProtocolState::irs);
                arqState_ = ArqSubState::irsFromIss;
                ++linkTurnovers_;
                lastArqDataFrameToHost_ = -1;
            } else if (frameType >= 0xE0 && queue_.queued() > 0) {  // ACK, and data to send
                debug("[ARDOPprotocol.ProcessedRcvdARQFrame] Protocol state IDLE, ACK Received with Data to send. Go to ISS Data "
                      "state.");
                setProtocolState(ProtocolState::iss);
                arqState_ = ArqSubState::issData;
                sendData(false);
            } else if (frameType == 0x29) {  // DISC (rule 1.5)
                debug("[ARDOPprotocol.ProcessRcvdARQFrame]  DISC frame received Send END...go to DISC state");
                endSessionOnDisc();
                finalId_.stop();
                finalId_.start(now());
                discRepeating_ = false;
                queue_.clear();
                setProtocolState(ProtocolState::disc);
                enbArqRpt_ = false;
            } else if (frameType == 0x2C) {  // END
                debug("[ARDOPprotocol.ProcessRcvdARQFrame]  END received ... going to DISC state");
                logStatsIfAccumulating();
                host_.command("DISCONNECTED");
                host_.command("STATUS ARQ CONNECTION ENDED WITH " + connection_.remoteCallsign);
                queue_.clear();
                sendEndId(connection_.calcLeader);
                setProtocolState(ProtocolState::disc);
                enbArqRpt_ = false;
                discRepeating_ = false;
            }
            return;

        case ProtocolState::iss:
            if (arqState_ == ArqSubState::issConReq) {  // calling, waiting for the IRS's ConAck
                if (ok && conAck) {  // rule 1.4
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ISS Measured RoundTrip = " + std::to_string(arqRtMeasuredMs_) +
                          " ms");
                    if (connection_.measuredRtMs == 0) connection_.measuredRtMs = arqRtMeasuredMs_;
                    connection_.sessionBw = sessionBandwidth(frameType);
                    calculateOptimumLeader(frame.timingMs, settings_.leaderLength);
                    arqState_ = ArqSubState::issConAck;
                    initializeFrameData();
                    connection_.receivedLeaderLen = demod.leaderReceivedMs();
                    const auto encoded = core::encodeConAckWithTiming(static_cast<std::uint8_t>(frameType),
                                                                      connection_.receivedLeaderLen, connection_.sessionId);
                    // No delay, so the IRS can measure its TX>RX delay.
                    sendFrame(modulate4Fsk(encoded, settings_.leaderLength), conAckLabel(encoded), 0);
                    frameRepeatInterval_ = computeInterFrameInterval(1500);
                    enbArqRpt_ = true;  // repeat the ConAck until the IRS answers
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] Compatible bandwidth received from IRS ConAck: " +
                          std::to_string(connection_.sessionBw) + " Hz");
                    lastFecIdSent_ = now();
                } else if (ok && frameType == 0x2D) {  // ConRejBusy (rule 1.5)
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ConRejBusy received from " + connection_.remoteCallsign +
                          " in ARQState " + std::string(displayName(arqState_)) + " ABORT Connect Request");
                    host_.command("REJECTEDBUSY " + connection_.remoteCallsign);
                    host_.command("STATUS ARQ CONNECTION REJECTED BY " + connection_.remoteCallsign +
                                  ", REMOTE STATION BUSY.");
                    abort();
                } else if (ok && frameType == 0x2E) {  // ConRejBW (rule 1.3)
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ConRejBW received from " + connection_.remoteCallsign +
                          " in ARQState " + std::string(displayName(arqState_)) + " ABORT Connect Request");
                    host_.command("REJECTEDBW " + connection_.remoteCallsign);
                    host_.command("STATUS ARQ CONNECTION REJECTED BY " + connection_.remoteCallsign + ", INCOMPATIBLE BW.");
                    abort();
                }
                return;
            }
            if (arqState_ == ArqSubState::issConAck) {
                if (ok && frameType >= 0xE0) {  // the IRS received our ConAck
                    if (rmtLeaderMeas_ == 0) {
                        rmtLeaderMeas_ = demod.remoteLeaderMeasureMs();
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] ISS RmtLeaderMeas=" + std::to_string(rmtLeaderMeas_) + " ms");
                    }
                    avgQuality_ = 0;
                    enbArqRpt_ = false;  // stop the ConAck repeats
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ACK received in ARQState " + std::string(displayName(arqState_)));
                    sendData(false);
                    arqConnected_ = true;
                    lastArqDataFrameAcked_ = 0;
                    pending_ = false;
                    post(monitor::Activity{"Connected " + connection_.remoteCallsign});  // mnuBusy
                    host_.command("CONNECTED " + connection_.remoteCallsign + " " + std::to_string(connection_.sessionBw));
                    host_.command("STATUS ARQ CONNECTION ESTABLISHED WITH " + connection_.remoteCallsign +
                                  ", SESSION BW = " + std::to_string(connection_.sessionBw) + " HZ");
                    arqState_ = ArqSubState::issData;
                    nakCtr_ = 0;
                    ackCtr_ = 0;
                } else if (ok && frameType == 0x2D) {
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ConRejBusy received from " + connection_.remoteCallsign +
                          " in ARQState " + std::string(displayName(arqState_)) + " ABORT Connect Request");
                    host_.command("REJECTEDBUSY " + connection_.remoteCallsign);
                    host_.command("STATUS ARQ CONNECTION REJECTED BY " + connection_.remoteCallsign +
                                  ", REMOTE STATION BUSY.");
                    abort();
                } else if (ok && frameType == 0x2E) {
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] ConRejBW received from " + connection_.remoteCallsign +
                          " in ARQState " + std::string(displayName(arqState_)) + " ABORT Connect Request");
                    host_.command("REJECTEDBW " + connection_.remoteCallsign);
                    host_.command("STATUS ARQ CONNECTION REJECTED BY " + connection_.remoteCallsign + ", INCOMPATIBLE BW.");
                    abort();
                } else if (frameType == 0x23) {
                    // The IRS has data and BREAKs: we missed its ACK to our
                    // ConAck, so take the BREAK as that ACK and turn over.
                    if (rmtLeaderMeas_ == 0) {
                        rmtLeaderMeas_ = demod.remoteLeaderMeasureMs();
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] ISS RmtLeaderMeas=" + std::to_string(rmtLeaderMeas_) + " ms");
                    }
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] BREAK received in ARQState " + std::string(displayName(arqState_)) +
                          " Processed as implied ACK");
                    queue_.clear();
                    if (!arqConnected_) {
                        post(monitor::Activity{"Connected " + connection_.remoteCallsign});  // mnuBusy
                        host_.command("CONNECTED " + connection_.remoteCallsign + " " +
                                      std::to_string(connection_.sessionBw));
                        host_.command("STATUS ARQ CONNECTION ESTABLISHED WITH " + connection_.remoteCallsign +
                                      ", SESSION BW = " + std::to_string(connection_.sessionBw) + " HZ");
                        arqConnected_ = true;
                    }
                    nakCtr_ = 0;
                    ackCtr_ = 0;
                    enbArqRpt_ = false;
                    sendAck(100, connection_.calcLeader, kArqDefaultDlyMs);
                    timeoutTrip_ = now();
                    setProtocolState(ProtocolState::irs);
                    arqState_ = ArqSubState::irsFromIss;
                    ++linkTurnovers_;
                    lastArqDataFrameToHost_ = -1;
                }
                return;
            }
            if (arqState_ == ArqSubState::issData) {
                if (checkForDisconnect()) return;
                if (!ok) return;  // keep repeating the data
                if (frameType >= 0xE0) {  // ACK
                    (void)queue_.take(0);  // the data being sent arrived
                    timeoutTrip_ = now();
                    if (lastFrameSentData_) {
                        ++ackCtr_;
                        debug("[ARDOPprotocol.ProcessRcvdARQFrame] Set bytLastARQDataFrameACKed to " +
                              text::hex(lastDataFrameSent_));
                        lastArqDataFrameAcked_ = lastDataFrameSent_;  // for the parity toggle
                        computeQualityAvg(38 + 2 * (frameType - 0xE0));
                        gearshift9();
                    }
                    nakCtr_ = 0;
                    enbArqRpt_ = false;  // a new data frame instead of a repeat
                    sendData(false);
                    return;
                }
                if (frameType <= 0x1F) {  // NAK
                    // The IRS keeps ACKing a frame it once passed, so a NAK
                    // means this frame never arrived.
                    if (lastFrameSentData_) {
                        ++nakCtr_;
                        computeQualityAvg(38 + 2 * frameType);
                        gearshift9();
                        if (shiftUpDn_ != 0) {
                            timeoutTrip_ = now();
                            nakCtr_ = 0;
                            sendData(true);  // the frame's data again, in the new mode
                        }
                        ackCtr_ = 0;
                    }
                    return;
                }
                if (frameType == 0x29) {  // DISC (rule 1.5)
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  DISC frame received Send END...go to DISC state");
                    endSessionOnDisc();
                    discRepeating_ = false;
                    finalId_.stop();
                    finalId_.start(now());
                    queue_.clear();
                    setProtocolState(ProtocolState::disc);
                    enbArqRpt_ = false;
                    return;
                }
                if (frameType == 0x2C) {  // END
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame]  END received ... going to DISC state");
                    logStatsIfAccumulating();
                    host_.command("DISCONNECTED");
                    host_.command("STATUS ARQ CONNECTION ENDED WITH " + connection_.remoteCallsign);
                    queue_.clear();
                    discRepeating_ = false;
                    sendEndId(connection_.calcLeader);
                    setProtocolState(ProtocolState::disc);
                    return;
                }
                if (frameType == 0x23) {
                    // We missed the IRS's last ACK to our ConAck and it is now
                    // BREAKing to become the ISS.
                    nakCtr_ = 0;
                    ackCtr_ = 0;
                    debug("[ARDOPprotocol.ProcessRcvdARQFrame] BREAK Rcvd from ARQState ISSData, Go to ProtocolState IRS & "
                          "substate IRSfromISS , send ACK");
                    host_.command(
                        "STATUS BREAK received from Protocol State ISS substate ISSData, new state IRS substate IRSfromISS @ " +
                        timestampEx());
                    queue_.clear();  // recoverable with RESTOREBUFFER
                    enbArqRpt_ = false;
                    sendAck(100, connection_.calcLeader, kArqDefaultDlyMs);
                    timeoutTrip_ = now();
                    setProtocolState(ProtocolState::irs);
                    arqState_ = ArqSubState::irsFromIss;
                    ++linkTurnovers_;
                    lastArqDataFrameToHost_ = -1;
                }
            }
            return;

        default: return;  // upstream logs an unhandled state
    }
}

// ---------------------------------------------------------------- sending data

void Modem::sendData(bool restoreQueue) {
    if (discRepeating_) return;
    if (restoreQueue) {
        debug("[ARDOPprotocol.SendData] Restoring " + std::to_string(qDataInProcess_.size()) + " bytes to OB Queue");
        queue_.restore(qDataInProcess_);
        connection_.bytesSent -= static_cast<int>(qDataInProcess_.size());
        qDataInProcess_.clear();
    }
    if (state_ != ProtocolState::iss) return;  // upstream logs IDLE as an error
    if (checkForDisconnect()) return;
    if (send10MinId()) {
        // Upstream blocks here until the ID has played (PTT on, then off,
        // within a 4 s safety limit), sleeps 200 ms and carries on.
        const auto start = now();
        continuations_.when([this] { return lastPtt_; }, start + 4s, [this, start] {
            continuations_.when([this] { return !lastPtt_; }, start + 4s, [this, start] {
                if (now() - start > 4s) {
                    sendDataFrame();
                    return;
                }
                continuations_.after(now() + 200ms, [this] { sendDataFrame(); });
            });
        });
        return;
    }
    sendDataFrame();
}

void Modem::sendDataFrame() {
    if (queue_.queued() > 0) {  // rule 2.1
        debug("[ARDOPprotocol.SendData] DataToSend = " + std::to_string(queue_.queued()) + " bytes, In ProtocolState ISS");
        std::uint8_t frameType = 0;
        bool psk = false;
        qDataInProcess_ = getNextFrameData(shiftUpDn_, frameType, psk, false);
        // Upstream's parity check here (`bytFrameToSend And &H1 =
        // bytLastDataFrameSent And &H1`) parses so that it is never true.
        const auto samples = modulateDataFrame(frameType, qDataInProcess_, true, connection_.calcLeader);
        sendFrame(samples.value_or(core::Samples{}), core::frameName(frameType), kArqDefaultDlyMs);
        lastFrameSentData_ = true;
        // Longer repeat intervals for more carriers (decoding time at the far end).
        switch (core::frameParameters(frameType).value_or(core::FrameParameters{}).numCarriers) {
            case 1: frameRepeatInterval_ = computeInterFrameInterval(1500); break;
            case 2: frameRepeatInterval_ = computeInterFrameInterval(1700); break;
            case 4: frameRepeatInterval_ = computeInterFrameInterval(1900); break;
            case 8: frameRepeatInterval_ = computeInterFrameInterval(2100); break;
            default: break;  // upstream logs 0 carriers
        }
        arqState_ = ArqSubState::issData;
        timeoutTrip_ = now();
        enbArqRpt_ = true;
        return;
    }
    // Nothing to send: IDLE, repeated, until the IRS BREAKs (rule 3.1).
    debug("[ARDOPprotocol.SendData] DataToSend = 0 bytes, ProtocolState ISS>IDLE (Rule 3.1)");
    lastFrameSentData_ = false;
    timeoutTrip_ = now();
    const auto encoded = core::encodeControl(0x24, connection_.sessionId);
    const auto samples = modulate4Fsk(encoded, connection_.calcLeader);
    debug("[ARDOPprotocol.SendData]  Send IDLE with Repeat, Set ProtocolState=IDLE ");
    setProtocolState(ProtocolState::idle);
    enbArqRpt_ = true;
    sendFrame(samples, core::frameName(0x24), kArqDefaultDlyMs);
    frameRepeatInterval_ = computeInterFrameInterval(2000);
    queue_.clear();  // reports BUFFER 0
}

bool Modem::send10MinId() {
    if (now() - lastFecIdSent_ <= 10min || discRepeating_) return false;
    debug("[ARDOPptocol.Send10MinID] Send ID Frame");
    enbArqRpt_ = false;
    const auto encoded = core::encodeIdFrame(connection_.localCallsign, settings_.gridSquare);
    sendFrame(modulate4Fsk(encoded, 0), idFrameName(connection_.localCallsign), kArqDefaultDlyMs);  // rule 4.0
    lastFecIdSent_ = now();
    return true;
}

int Modem::irsNegotiateBw(int conReqType) {
    const auto bw = text::upper(settings_.arqBandwidth);
    const int t = conReqType;
    const auto accept = [this](int hz, int conAck) {
        connection_.sessionBw = hz;
        return conAck;
    };
    if (bw == "200FORCED" || bw == "200MAX") {
        if ((t >= 0x31 && t <= 0x34) || t == 0x35) return accept(200, 0x39);
    } else if (bw == "500FORCED") {
        if ((t >= 0x32 && t <= 0x34) || t == 0x36) return accept(500, 0x3A);
    } else if (bw == "1000FORCED") {
        if ((t >= 0x33 && t <= 0x34) || t == 0x37) return accept(1000, 0x3B);
    } else if (bw == "2000FORCED") {
        if (t == 0x34 || t == 0x38) return accept(2000, 0x3C);
    } else if (bw == "500MAX") {
        if ((t >= 0x32 && t <= 0x34) || t == 0x36) return accept(500, 0x3A);
        if (t == 0x31) return accept(200, 0x39);
    } else if (bw == "1000MAX") {
        if ((t >= 0x33 && t <= 0x34) || t == 0x37) return accept(1000, 0x3B);
        if (t == 0x31) return accept(200, 0x39);
        if (t == 0x32) return accept(500, 0x3A);
    } else if (bw == "2000MAX") {
        if (t == 0x34 || t == 0x38) return accept(2000, 0x3C);
        if (t == 0x31) return accept(200, 0x39);
        if (t == 0x32) return accept(500, 0x3A);
        if (t == 0x33) return accept(1000, 0x3B);
    }
    return 0x2E;  // ConRejBW
}

void Modem::calculateOptimumLeader(int reportedReceivedLeaderMs, int leaderSentMs) {
    connection_.calcLeader = std::max(160, 120 + leaderSentMs - reportedReceivedLeaderMs);
    debug("[ARDOPprotocol.CalcualteOptimumLeader] Leader Sent=" + std::to_string(leaderSentMs) +
          "  ReportedReceived=" + std::to_string(reportedReceivedLeaderMs) +
          "  Calculated=" + std::to_string(connection_.calcLeader));
}

void Modem::initializeFrameData() {
    std::uint8_t type = 0;
    bool psk = false;
    (void)getNextFrameData(shiftUpDn_, type, psk, true);
}

OutboundQueue::Bytes Modem::getNextFrameData(int& upDn, std::uint8_t& frameTypeToSend, bool& psk, bool initialize) {
    if (initialize) {
        frameTypesForBw_ = core::dataModes(connection_.sessionBw, settings_.tuningRange);
        shiftUpThresholds_ = core::shiftUpThresholds(connection_.sessionBw, settings_.tuningRange);
        frameTypePtr_ = 2;  // start near the middle for every bandwidth
        currentFrameType_ = frameTypesForBw_.size() > 2 ? frameTypesForBw_[2] : 0;
        debug("[ARDOPprotocol.GetNextFrameData] Initial Frame Type: " + std::string(core::frameName(currentFrameType_)));
        upDn = 0;
        framePending_ = false;
        return {};
    }
    const int last = static_cast<int>(frameTypesForBw_.size()) - 1;
    std::string_view shift;  // strShift
    if (upDn < 0) {  // more robust
        if (frameTypePtr_ > 0) {
            frameTypePtr_ = std::max(0, frameTypePtr_ + upDn);
            currentFrameType_ = frameTypesForBw_[static_cast<std::size_t>(frameTypePtr_)];
            shift = "Shift Down";
        }
        upDn = 0;
    } else if (upDn > 0) {  // faster
        if (frameTypePtr_ < last) {
            frameTypePtr_ = std::min(last, frameTypePtr_ + upDn);
            currentFrameType_ = frameTypesForBw_[static_cast<std::size_t>(frameTypePtr_)];
            shift = "Shift Up";
        }
        upDn = 0;
    }
    if (!core::isDataFrame(currentFrameType_)) return {};  // upstream logs it
    // Always toggle the parity from the last frame ACKed, so a mode shift
    // before the IRS ACKs the new type cannot repeat a parity.
    int branch = 0;  // the N of upstream's "GetNextFrameData]N" line
    if (lastArqDataFrameAcked_ > 0) {
        frameTypeToSend = (lastArqDataFrameAcked_ & 1) ? currentFrameType_ & 0xFE : currentFrameType_ | 1;
        branch = (lastArqDataFrameAcked_ & 1) ? 1 : 2;
    } else {
        frameTypeToSend = (lastDataFrameSent_ & 1) ? currentFrameType_ & 0xFE : currentFrameType_ | 1;
        branch = (lastDataFrameSent_ & 1) ? 3 : 4;
    }
    debug("[ARDOPprotocol.GetNextFrameData]" + std::to_string(branch) + " Set bytFrameTypeToSend to " +
          text::hex(frameTypeToSend));
    lastDataFrameSent_ = frameTypeToSend;
    if (shift.empty())
        debug("[ARDOPprotocol.GetNextFrameData] No shift, Frame Type: " + std::string(core::frameName(frameTypeToSend)));
    else
        debug("ARDOPprotocol.GetNextFrameData] " + std::string(shift) + ", Frame Type: " +
              std::string(core::frameName(frameTypeToSend)));
    psk = core::frameName(frameTypeToSend).find("PSK") != std::string_view::npos;
    const auto info = core::frameParameters(currentFrameType_).value_or(core::FrameParameters{});
    debug("*** Call GetDatFromQueue[GetNextFrameData] 1");
    return getDataFromQueue(info.dataLength * info.numCarriers);
}

void Modem::computeQualityAvg(int reportedQuality) {
    constexpr double alpha = 0.6;  // smaller = smoother but slower shifting
    if (avgQuality_ == 0) {
        avgQuality_ = reportedQuality;
        debug("[ARDOPprotocol.ComputeQualityAvg] Initialize AvgQuality=" + std::to_string(avgQuality_));
    } else {
        avgQuality_ = vb::cint(avgQuality_ * (1 - alpha) + alpha * reportedQuality);  // Math.Round: ties to even
        debug("[ARDOPprotocol.ComputeQualityAvg] Reported Quality=" + std::to_string(reportedQuality) +
              "  New Avg Quality=" + std::to_string(avgQuality_));
    }
}

void Modem::gearshift9() {
    const int bytesRemaining = queue_.queued();
    const int last = static_cast<int>(frameTypesForBw_.size()) - 1;
    const auto cancelIf = [&](bool fits) {
        if (fits) shiftUpDn_ = 0;
    };
    const auto mode = [this](int ptr) { return modeName(frameTypesForBw_[static_cast<std::size_t>(ptr)]); };
    if (frameTypePtr_ > 0 && nakCtr_ >= 2) {  // two NAKs without an ACK: shift down
        debug("[ARDOPprotocol.Gearshift_9] intNAKCtr=" + std::to_string(nakCtr_) + " Shift down from Frame type " +
              mode(frameTypePtr_) + " New Mode: " + mode(frameTypePtr_ - 1));
        shiftUpDn_ = -1;
        avgQuality_ = 0;  // the next quality becomes the average
        nakCtr_ = 0;
        ackCtr_ = 0;
    } else if (frameTypePtr_ <= last && avgQuality_ > shiftUpThresholds_[static_cast<std::size_t>(frameTypePtr_)] &&
               frameTypePtr_ < last && ackCtr_ >= 2) {
        debug("[ARDOPprotocol.Gearshift_9] intACKCtr=" + std::to_string(ackCtr_) + " Shift Up from Frame type " +
              mode(frameTypePtr_) + " New Mode: " + mode(frameTypePtr_ + 1));
        shiftUpDn_ = 1;  // unless what is left fits the current mode
        if (settings_.tuningRange == 0) {  // FM-only modes
            switch (frameTypePtr_) {
                case 0: cancelIf(bytesRemaining <= 64); break;
                case 1: cancelIf(bytesRemaining <= 128); break;
                case 2: cancelIf(bytesRemaining <= 400); break;
                default: break;
            }
        } else if (connection_.sessionBw == 200) {
            switch (frameTypePtr_) {
                case 0:
                case 1: cancelIf(bytesRemaining <= 32); break;
                case 2: cancelIf(bytesRemaining <= 64); break;
                case 3: cancelIf(bytesRemaining <= 216); break;
                default: break;
            }
        } else if (connection_.sessionBw == 500) {
            switch (frameTypePtr_) {
                case 0:
                case 1: cancelIf(bytesRemaining <= 32); break;
                case 2: cancelIf(bytesRemaining <= 64); break;
                case 3: cancelIf(bytesRemaining <= 128); break;
                case 4: cancelIf(bytesRemaining <= 432); break;
                default: break;
            }
        }
    } else if (connection_.sessionBw == 1000) {
        // Upstream: these hang off the outer If, so they never cancel a
        // shift up (docs/PORTING.md).
        switch (frameTypePtr_) {
            case 0: cancelIf(bytesRemaining <= 32); break;
            case 1: cancelIf(bytesRemaining <= 64); break;
            case 2: cancelIf(bytesRemaining <= 128); break;
            case 3: cancelIf(bytesRemaining <= 256); break;
            case 4: cancelIf(bytesRemaining <= 864); break;
            default: break;
        }
    } else if (connection_.sessionBw == 2000) {
        switch (frameTypePtr_) {
            case 0: cancelIf(bytesRemaining <= 32); break;
            case 1: cancelIf(bytesRemaining <= 64); break;
            case 2: cancelIf(bytesRemaining <= 128); break;
            case 3: cancelIf(bytesRemaining <= 256); break;
            case 4: cancelIf(bytesRemaining <= 512); break;
            case 5: cancelIf(bytesRemaining <= 1728); break;
            default: break;
        }
    }
    if (debugging()) {
        const int newPtr = frameTypePtr_ + shiftUpDn_;
        const std::string newMode = newPtr >= 0 && newPtr <= last ? mode(newPtr) : std::string();
        if (shiftUpDn_ == 0)
            debug("[ARDOPprotocol.Gearshift_9]  AvgQuality=" + std::to_string(avgQuality_) + "  No Shift, current mode: " +
                  newMode + " Bytes remaining= " + std::to_string(bytesRemaining));
        else
            debug("[ARDOPprotocol.Gearshift_9] ShiftUpDn =" + std::to_string(shiftUpDn_) +
                  ", AvgQuality=" + std::to_string(avgQuality_) + "  Resetting to  to 0,  New Mode: " + newMode +
                  " Bytes remaining= " + std::to_string(bytesRemaining));
    }
    if (shiftUpDn_ != 0) {
        avgQuality_ = 0;
        nakCtr_ = 0;
        ackCtr_ = 0;
    }
    if (shiftUpDn_ < 0)
        ++shiftDowns_;
    else if (shiftUpDn_ > 0)
        ++shiftUps_;
}

bool Modem::checkForDisconnect() {
    if (!arqDisconnect_) return false;
    debug("[ARDOPprotocol.CheckForDisconnect]  ARQ Disconnect ...Sending DISC (repeat)");
    host_.command("STATUS INITIATING ARQ DISCONNECT");
    sendControl(0x29, connection_.sessionId, connection_.calcLeader, kArqDefaultDlyMs);  // DISC, repeated
    frameRepeatInterval_ = computeInterFrameInterval(2000);
    repeatCount_ = 1;
    arqDisconnect_ = false;
    discRepeating_ = true;
    enbArqRpt_ = false;
    return true;
}

// ---------------------------------------------------------------- repeats

bool Modem::getNextArqFrame() {
    debug("GetNextARQFrame intPingRpt=" + std::to_string(pingRepeats_));  // unconditional upstream
    if (abort_) {  // ABORT (dirty disconnect)
        debug("[ARDOPprotocol.GetNextARQFrame] ABORT...going to ProtocolState DISC, Return False");
        // Adopted fix (2026-11-02): retire the unsent frame too, so it
        // cannot be played from DISC.
        framePending_ = false;
        queue_.clear();
        setProtocolState(ProtocolState::disc);
        abort_ = false;
        enbArqRpt_ = false;
        discRepeating_ = false;
        return false;
    }
    if (cancelPendingArqConnection()) return false;
    if (discRepeating_) {  // our DISC, waiting for END
        if (++repeatCount_ > 5) {
            host_.command("STATUS END NOT RECEIVED CLOSING ARQ SESSION WITH " + connection_.remoteCallsign);
            discRepeating_ = false;
            enbArqRpt_ = false;
            queue_.clear();
            setProtocolState(ProtocolState::disc);
            repeatCount_ = 0;
            return false;
        }
        return true;
    }
    if (state_ == ProtocolState::iss && arqState_ == ArqSubState::issConReq) {  // ConReq repeats
        if (++repeatCount_ > settings_.arqConReqRepeats) {
            queue_.clear();
            setProtocolState(ProtocolState::disc);
            repeatCount_ = 0;
            if (!text::trim(connection_.remoteCallsign).empty()) {
                host_.command("STATUS CONNECT TO " + connection_.remoteCallsign + " FAILED!");
                initializeConnection();
            } else {
                host_.command("STATUS END ARQ CALL");
            }
            return false;
        }
        return true;
    }
    // (Upstream's ISS + IRSConAck branch here can never match.)
    const bool connectedState = state_ == ProtocolState::iss || state_ == ProtocolState::idle ||
                                state_ == ProtocolState::irs || state_ == ProtocolState::irsToIss;
    if (connectedState && std::chrono::duration<double>(now() - timeoutTrip_).count() > settings_.arqTimeout) {
        if (!timeoutTriggered_) {  // rule 1.7
            debug("[ARDOPprotocol.GetNexARQFrame] Timeout setting SendTimeout timer to start.");
            enbArqRpt_ = false;
            timeoutTriggered_ = true;
            sendTimeout_.start(now());
        }
        return false;
    }
    if (state_ == ProtocolState::disc && pingRepeats_ > 0) {
        if (++repeatCount_ <= pingRepeats_ && pingRepeating_) {
            return true;  // upstream also sets dttLastPINGSent: unused here (PINGACK, docs/PORTING.md)
        }
        pingRepeats_ = 0;
        post(monitor::Activity{});  // hide the "Pinging" item
        pingRepeating_ = false;
        return false;
    }
    if (state_ == ProtocolState::disc) {
        arqDisconnect_ = false;
        return false;
    }
    return enbArqRpt_;  // set and cleared by processRcvdArqFrame
}

bool Modem::cancelPendingArqConnection() {
    // A host DISCONNECT while the connection is still being negotiated.
    if (!arqDisconnect_) return false;
    if (arqState_ != ArqSubState::issConReq && arqState_ != ArqSubState::irsConAck) return false;
    debug("[ARDOPprotocol.CancelPendingARQConnection] Cancel pending ARQ negotiation");
    framePending_ = false;
    enbArqRpt_ = false;
    discRepeating_ = false;
    repeatCount_ = 0;
    queue_.clear();
    setProtocolState(ProtocolState::disc);
    initializeConnection();
    return true;
}

}  // namespace ardop::protocol
