// FEC and unconnected traffic: ARDOPprotocol.vb's StartFEC, GetNextFECFrame,
// ProcessRcvdFECDataFrame, ProcessUnconnectedConReqFrame, ProcessPingFrame,
// SendPING, Abort and AddTagToDataAndSendToHost, the FEC half of
// ProcessNewSamples' dispatch, and Main.SendID (ARDOP_Win 1.0.2.9).

#include <algorithm>
#include <chrono>
#include <string>

#include "ardop/core/callsign.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/protocol/modem.hpp"
#include "text.hpp"

namespace ardop::protocol {

using namespace std::chrono_literals;

using text::bytes;
using text::trim;
using text::upper;

// ---------------------------------------------------------------- helpers

std::optional<core::Samples> Modem::modulateDataFrame(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                                      bool fsk600, int leaderMs) const {
    const auto info = core::frameParameters(frameType);
    if (!info) return std::nullopt;
    if (!fsk600 && info->modulation == core::Modulation::FSK4 && info->baud == 600) return std::nullopt;
    const auto encoded = core::encodeDataFrame(frameType, data, connection_.sessionId);
    if (!encoded) return std::nullopt;
    return modulator_.modulate(*encoded, {leaderMs == 0 ? settings_.leaderLength : leaderMs, settings_.trailerLength});
}

std::string Modem::idFrameName(std::string_view call) const {
    return std::string(core::frameName(0x30)) + "_" + upper(trim(call)) + " [" + trim(settings_.gridSquare) + "]";
}

void Modem::addTagToDataAndSendToHost(std::span<const std::uint8_t> data, std::string_view tag) {
    if (tag != "ARQ" && tag != "FEC" && tag != "ERR" && tag != "IDF") return;
    connection_.bytesReceived += static_cast<int>(data.size());
    debug("[AddTagToDataAndSendToHost] Tag:" + std::string(tag) + " +bytes=" + std::to_string(data.size()),
          DebugGate::commandTrace);
    host_.data(tag, data);
}

bool Modem::isCallToMe(std::string_view target) const {
    if (target == settings_.callsign) return true;
    return std::ranges::find(settings_.auxCalls, target) != settings_.auxCalls.end();
}

// ---------------------------------------------------------------- FEC send

bool Modem::startFec(std::span<const std::uint8_t> data, std::string_view mode, int repeats, bool sendId) {
    settings_.fecRepeats = repeats;
    if (state_ == ProtocolState::fecSend) {  // already sending: just queue
        queue_.add(data);
        debug("[ARDOPprotocol.StartFEC] " + std::to_string(data.size()) +
              " bytes received while in FECSend state...append to data to send.");
        return true;
    }
    if (data.empty() && queue_.queued() == 0) {  // upstream first waits up to 1 s for data
        debug("[ARDOPprotocol.StartFEC] No data to send!");
        return false;
    }
    if (repeats < 0 || repeats > 5) return false;
    if (!core::isValidCallsignSyntax(settings_.callsign)) return false;
    const auto wanted = upper(mode);
    const auto modes = core::allDataModes();
    const auto found = std::ranges::find(modes, std::string_view(wanted));
    if (found == modes.end()) return false;
    fecMode_ = std::string(*found);
    whenSilent([this, copy = std::vector<std::uint8_t>(data.begin(), data.end()), sendId] {
        startFecTransmit(copy, sendId);
    });
    return true;
}

void Modem::startFecTransmit(const std::vector<std::uint8_t>& data, bool sendId) {
    abort_ = false;
    frameRepeatInterval_ = 400;
    queue_.add(data);
    setProtocolState(ProtocolState::fecSend);
    sendIdFrame_ = sendId;
    frameType_ = core::frameCode(fecMode_ + ".E");
    // A new session starts on the other parity from the last data frame sent.
    const bool flip = (frameType_ & 1) == (lastDataFrameSent_ & 1);
    if (sendId) {
        sendFrame(modulate4Fsk(core::encodeIdFrame(settings_.callsign, settings_.gridSquare), 0),
                  idFrameName(settings_.callsign));
        fecFramesSent_ = 0;
        lastFecIdSent_ = now();
        if (flip) frameType_ ^= 1;
        return;
    }
    if (flip) frameType_ ^= 1;
    fecParams_ = core::frameParameters(frameType_).value_or(core::FrameParameters{});
    const auto frameData = getDataFromQueue(fecParams_.dataLength * fecParams_.numCarriers);
    const auto samples = modulateDataFrame(frameType_, frameData).value_or(core::Samples{});
    lastDataFrameSent_ = frameType_;
    sendFrame(samples, core::frameName(frameType_));
    debug("[ARDOPProtocol.StartFEC] frame sent = " + std::string(core::frameName(frameType_)));
    fecFramesSent_ = 1;
}

bool Modem::getNextFecFrame() {
    const int cycle = settings_.fecRepeats + 1;
    if (abort_) {
        queue_.clear();
        pingRepeats_ = 0;
        debug("[GetNextFECFrame] FECAbort. Going to DISC state");
        keyPtt(false);  // insurance for PTT off
        setProtocolState(ProtocolState::disc);
        return false;
    }
    if (fecFramesSent_ == -1) {
        debug("[GetNextFECFrame] intFECFramesSent = -1.  Going to DISC state");
        queue_.clear();
        setProtocolState(ProtocolState::disc);
        keyPtt(false);
        return false;
    }
    if (queue_.queued() == 0 && fecFramesSent_ % cycle == 0 && state_ == ProtocolState::fecSend) {  // all sent
        debug("[GetNextFECFrame] All data and repeats sent.  Going to DISC state");
        fecFramesSent_ = 0;
        queue_.clear();
        setProtocolState(ProtocolState::disc);
        keyPtt(false);
        return false;
    }
    if (pingRepeats_ > 0 && state_ == ProtocolState::disc) {
        if (fecFramesSent_ >= pingRepeats_ - 1 || !pingRepeating_) {
            debug("[GetNextFECFrame]A intPINGRepeats=" + std::to_string(pingRepeats_) +
                  " intFECFramesSent=" + std::to_string(fecFramesSent_));
            fecFramesSent_ = 0;
            pingRepeats_ = 0;
            keyPtt(false);
            post(monitor::Activity{});  // hide the "Pinging" item
            pingRepeating_ = false;
            return false;
        }
        ++fecFramesSent_;
        debug("[GetNextFECFrame]B intPINGRepeats=" + std::to_string(pingRepeats_) +
              " intFECFramesSent=" + std::to_string(fecFramesSent_));
        return true;
    }
    if (state_ != ProtocolState::fecSend) return false;
    if (fecFramesSent_ == 0) {  // the first data frame after the ID
        fecParams_ = core::frameParameters(frameType_).value_or(core::FrameParameters{});
        const auto data = getDataFromQueue(fecParams_.dataLength * fecParams_.numCarriers);
        // Upstream modulates every 4FSK frame here with Mod4FSKData, which
        // throws for 600 baud; MainPoll catches it and nothing more is sent.
        const auto samples = modulateDataFrame(frameType_, data, false);
        if (!samples) return false;
        lastDataFrameSent_ = frameType_;
        sendFrame(*samples, core::frameName(frameType_));
        debug("[ARDOPProtocol.StartFEC] frame sent = " + std::string(core::frameName(frameType_)));
        fecFramesSent_ = 1;
        return true;
    }
    if (fecFramesSent_ % cycle == 0) {  // next frame, other parity
        debug("*** Call GetDatFromQueue[GetNextFECFrame] 2 intFECFramesSent=" + std::to_string(fecFramesSent_));
        const auto data = getDataFromQueue(fecParams_.dataLength * fecParams_.numCarriers);
        frameType_ ^= 1;
        debug("[GetNextFECFrame]2 New Frame Type:" + std::string(core::frameName(frameType_)));
        if (fecParams_.modulation == core::Modulation::QAM16)
            debug("[GetNextFECFrame]2 16QAM bytData size=" + std::to_string(data.size()));
        sendFrame(modulateDataFrame(frameType_, data).value_or(core::Samples{}), core::frameName(frameType_));
        ++fecFramesSent_;
        lastDataFrameSent_ = frameType_;
        return true;
    }
    if (now() - lastFecIdSent_ > 10min) {
        // The ID replaces the frame being repeated (CreateWaveStream, no
        // SendFrame), so the remaining repeats of this frame send the ID.
        createWaveStream(modulate4Fsk(core::encodeIdFrame(settings_.callsign, settings_.gridSquare), 0));
        lastFecIdSent_ = now();
        return true;
    }
    ++fecFramesSent_;  // a repeat of the same frame
    return true;
}

void Modem::abort() {
    abort_ = true;
    // Adopted fix (2026-11-02): an ISS frame that has not started playing is
    // retired at once too; 1.0.2.9 sent it first.
    if (state_ == ProtocolState::idle || state_ == ProtocolState::irs || state_ == ProtocolState::irsToIss ||
        (state_ == ProtocolState::iss && !soundIsPlaying()))
        getNextArqFrame();
}

void Modem::abortNow() {
    // getNextArqFrame's ABORT branch, without waiting for the next frame.
    abort_ = false;
    framePending_ = false;
    enbArqRpt_ = false;
    discRepeating_ = false;
    queue_.clear();
    setProtocolState(ProtocolState::disc);
}

// ---------------------------------------------------------------- ID and PING

void Modem::sendId(bool withCwId) {
    const auto grid = settings_.gridSquare;
    const auto shown = bytes(" " + settings_.callsign + ":[" + grid + "] ");
    addTagToDataAndSendToHost(shown, "IDF");
    auto samples = modulate4Fsk(core::encodeIdFrame(settings_.callsign, grid), 0);
    std::string name = idFrameName(settings_.callsign);
    if (withCwId) {
        // ReDim Preserve intSamples(Length + 4800): 4801 samples of silence.
        samples.resize(samples.size() + 4801, 0);
        const auto cw = modulator_.cwId("DE " + settings_.callsign);
        samples.insert(samples.end(), cw.begin(), cw.end());
        name += " + CWID";
    }
    if (!soundIsPlaying()) {
        createWaveStream(samples);
        lastWaveName_ = name;
        playSoundStream();
    }
}

void Modem::sendFskCwId() {
    if (soundIsPlaying()) return;
    createWaveStream(modulator_.cwId("DE " + settings_.callsign));
    lastWaveName_ = "FSK CWID:  DE " + settings_.callsign;
    playSoundStream();
}

void Modem::sendTwoToneTest() {
    if (soundIsPlaying()) return;
    createWaveStream(modulator_.twoToneTest());
    lastWaveName_ = "5 Sec 50Baud Two Tone";
    playSoundStream();
}

bool Modem::sendPing(std::string_view myCall, std::string_view targetCall, int repeats) {
    const auto encoded = core::encodePing(myCall, targetCall);
    if (!encoded || encoded->empty()) return false;
    const auto samples = modulate4Fsk(encoded, settings_.leaderLength);
    abort_ = false;
    timeoutTrip_ = now();
    frameRepeatInterval_ = 2000;
    sendFrame(samples, std::string(core::frameName((*encoded)[0])) + "_" + upper(trim(myCall)) + ">" + upper(trim(targetCall)),
              kArqDefaultDlyMs);
    repeatCount_ = 1;
    debug("[SendPING] strMycall=" + std::string(myCall) + "  strTargetCall=" + std::string(targetCall) +
          "  Repeat=" + std::to_string(repeats));
    pingRepeats_ = repeats;
    pingRepeating_ = true;
    post(monitor::Activity{"Pinging " + std::string(targetCall)});
    return true;
}

// ---------------------------------------------------------------- receive

core::FrameTypeContext Modem::frameTypeContext() {
    core::FrameTypeContext c;
    c.issOrIdle = state_ == ProtocolState::iss || state_ == ProtocolState::idle;
    c.pending = pending_;
    c.connected = arqConnected_;
    c.sessionId = connection_.sessionId;
    c.pendingSessionId = pendingSessionId_;
    c.lastArqSessionId = lastArqSessionId_;
    c.awaitingConAck = state_ == ProtocolState::irs && arqState_ == ArqSubState::irsConAck;  // adopted fix
    return c;
}

core::DecodeContext Modem::decodeContext() { return {state_ == ProtocolState::disc, listen_}; }

void Modem::frameTypeDetected(int frameType) {
    debugFrameType(frameType);
    if (monitorSink_) {
        postConstellation();  // Acquire4FSKFrameType's Update4FSKConstellation
        if (frameType == -1)
            post(monitor::ReceivedFrame{});  // poor decode: clear lblRcvFrame
        else if (frameType >= 0 && !core::isShortControlFrame(static_cast<std::uint8_t>(frameType)))
            post(monitor::ReceivedFrame{monitor::ReceivedFrame::Frame{
                std::string(core::frameName(static_cast<std::uint8_t>(frameType))), monitor::ReceivedFrame::Phase::receiving}});
    }
    if ((frameType > 0x30 && frameType < 0x39) || frameType == 0x3E)
        host_.command("PENDING");  // early notice to stop scanners on ConReq or Ping
    if (frameType >= 0 && settings_.protocolMode == ProtocolMode::fec &&
        core::isDataFrame(static_cast<std::uint8_t>(frameType)) && state_ != ProtocolState::fecSend)
        setProtocolState(ProtocolState::fecRcv);
}

void Modem::postConstellation() {
    if (auto c = receiver_.demodulator().takeConstellation()) post(monitor::Quality{std::move(*c)});
}

std::string Modem::receivedLabel(int frameType, const core::DecodedFrame& frame) const {
    const auto t = static_cast<std::uint8_t>(frameType);
    const std::string name(core::frameName(t));
    if (t <= 0x1F || t >= 0xE0) return name + "_Q" + std::to_string(38 + 2 * (t & 0x1F));  // DecodeACKNAK's tag
    if (core::isShortControlFrame(t)) return name;
    if (t >= 0x39 && t <= 0x3C) return frame.timingMs >= 0 ? name + "_" + std::to_string(frame.timingMs) + " ms" : name;
    if (t == 0x30) return frame.callId.empty() ? name : name + "_" + frame.callId + " " + frame.gridSquare;
    if (t >= 0x31 && t <= 0x38) return name + " " + frame.caller + ">" + frame.target;
    if (t == 0x3D) {  // decoded only in DISC; otherwise the label stays empty
        if (state_ != ProtocolState::disc) return {};
        if (!frame.ok) return name + " Q=" + std::to_string(frame.quality);
        return name + (frame.snDb > 20 ? std::string("_S:N> 20db") : "_S:N= " + std::to_string(frame.snDb) + "db") +
               " Q= " + std::to_string(frame.quality);
    }
    if (t == 0x3E) {  // decoded only in DISC with LISTEN on
        if (state_ != ProtocolState::disc || !listen_) return {};
        if (!frame.ok) return name + " Q=" + std::to_string(frame.quality);
        return name + "_" + frame.caller + ">" + frame.target + " S:N=" + std::to_string(frame.snDb) +
               " Q=" + std::to_string(frame.quality);
    }
    return name;
}

void Modem::debugFrameType(int frameType) const {
    if (!debugging()) return;
    const auto& demod = receiver_.demodulator();
    // strDecodeCapture: what the leader search found for this frame.
    const std::string capture = "Ldr; S:N(3KHz) Early=" + vbFormatFixed(demod.leaderSnEarlyDb(), 0) +
                                "dB, Full=" + vbFormatFixed(demod.leaderSnFullDb(), 0) +
                                "dB, Offset=" + vbFormatFixed(receiver_.offsetHz(), 1) + "Hz ";
    const auto& decision = demod.lastFrameTypeDecision();
    const auto name = [](int type) { return std::string(core::frameName(static_cast<std::uint8_t>(type))); };
    const auto d = [&](int i) { return vbFormatFixed(decision->minDistance[static_cast<std::size_t>(i)], 2, false); };
    if (frameType >= 0 && decision && decision->rule > 0) {
        // Rules 1 and 6 compare the first byte with the 0xFF / previous session copy (D3).
        const bool d3 = decision->rule == 1 || decision->rule == 6;
        debug("[Frame Type OK]" + std::to_string(decision->rule) + " " + name(frameType) + ", D1=" + d(0) +
              (d3 ? ", D3=" + d(2) : ", D2=" + d(1)) + "  " + capture);
        return;
    }
    // Upstream writes a bare "[Frame Type Fail]" only where no branch
    // applies; this port writes it for every rejected type, with the
    // closest candidates (docs/PORTING.md).
    if (!decision) {
        debug("[Frame Type Fail]  " + capture);
        return;
    }
    debug("[Frame Type Fail] D1=" + name(decision->typeAtMin[0]) + " " + d(0) + ", D2=" + name(decision->typeAtMin[1]) +
          " " + d(1) + ", D3=" + name(decision->typeAtMin[2]) + " " + d(2) + "  " + capture);
}

void Modem::debugDecodedFrame(int frameType, const core::DecodedFrame& frame) const {
    if (!debugging() && !debugging(DebugGate::commandTrace)) return;
    if (frameType >= 0x39 && frameType <= 0x3C && frame.ok)
        debug("[DemodDecode4FSKConACK]  Remote reported My leader timing : " + std::to_string(frame.timingMs) + " ms");
    if (frameType == 0x3D && frame.ok)
        debug(frame.snDb == 21 ? "[DemodDecode4FSKPingACK]  S:N> 20 dB Quality=" + std::to_string(frame.quality)
                               : "[DemodDecode4FSKPingACK]  S:N= " + std::to_string(frame.snDb) +
                                     " dB Quality=" + std::to_string(frame.quality));
    if (frameType == 0x3E && frame.ok)
        debug("[DemodDecode4FSKPing] PING " + frame.caller + ">" + frame.target + " S:N=" + std::to_string(frame.snDb) +
                  " Q=" + std::to_string(frame.quality),
              DebugGate::commandTrace);
    const std::string name(core::frameName(static_cast<std::uint8_t>(frameType)));
    if (frame.constellationQuality > 0) {
        const auto q = std::to_string(receiver_.demodulator().lastReceivedFrameQuality());
        debug(frame.ok ? "[DecodeFrame] Frame: " + name + " PASS, Quality= " + q : "[DecodeFrame] " + name + " FAIL, Quality= " + q);
    } else {
        debug("[DecodeFrame] " + name + (frame.ok ? " PASS" : " FAIL"));
    }
}

void Modem::frameReceived(int frameType, const core::DecodedFrame& frame) {
    debugDecodedFrame(frameType, frame);
    // DemodDecode4FSKConACK: stcConnection.intReportedLeaderLen, for LogStats.
    if (frameType >= 0x39 && frameType <= 0x3C && frame.ok) connection_.reportedLeaderLen = frame.timingMs;
    if (monitorSink_) {  // DecodeFrame: the plot while demodulating, then lblRcvFrame
        postConstellation();
        post(monitor::ReceivedFrame{monitor::ReceivedFrame::Frame{
            receivedLabel(frameType, frame),
            frame.ok ? monitor::ReceivedFrame::Phase::decoded : monitor::ReceivedFrame::Phase::failed}});
    }
    // DecodeFrame's PingAck case (decoded only in DISC): to the host.
    // Deliberate deviation (docs/PORTING.md, 2026-12-07): every PingAck is
    // reported.  Upstream reports only within 5 s of the last PING repeat,
    // but compares local Now with a UTC time, so in practice the window
    // depends on the time zone (always open in the Americas, never east of
    // UTC); docs/PORTING.md.
    if (frameType == 0x3D && frame.ok)
        host_.command("PINGACK " + std::to_string(frame.snDb) + " " + std::to_string(frame.quality));
    // DemodDecode4FSKPing (a good Ping is decoded only in DISC with LISTEN
    // on): the host hears of every Ping, to it or not, before
    // ProcessPingFrame answers.
    if (frameType == 0x3E && frame.ok) {
        host_.command("PING " + frame.caller + ">" + frame.target + " " + std::to_string(frame.snDb) + " " +
                      std::to_string(frame.quality));
        // stcLastPing, for LogStats.
        lastPing_ = LastPing{frame.caller, wallClock_ ? wallClock_() : std::chrono::system_clock::now(), frame.snDb,
                             frame.quality};
    }
    const auto type = static_cast<std::uint8_t>(frameType);
    const bool data = core::isDataFrame(type);
    const bool fec = settings_.protocolMode == ProtocolMode::fec;
    if (frame.ok) {
        if (fec) {
            if (data)
                processRcvdFecDataFrame(frameType, frame.data, true);
            else if (frameType == 0x30)
                addTagToDataAndSendToHost(frame.data, "IDF");
            else if (frameType >= 0x31 && frameType <= 0x38)
                processUnconnectedConReqFrame(frameType, frame);
            else if (frameType == 0x3E)
                processPingFrame(frame);
        } else if (!timeoutTriggered_) {
            processRcvdArqFrame(frameType, frame);
        } else if (state_ == ProtocolState::disc && monitor_) {
            if (frameType == 0x30)
                addTagToDataAndSendToHost(frame.data, "IDF");
            else if (frameType >= 0x31 && frameType <= 0x38)
                processUnconnectedConReqFrame(frameType, frame);
            else if (data)
                processRcvdFecDataFrame(frameType, frame.data, true);
        }
    } else if (fec) {
        if (data)
            processRcvdFecDataFrame(frameType, frame.data, false);
        else if (frameType == 0x30)
            addTagToDataAndSendToHost(frame.data, "ERR");
    } else {
        if (state_ == ProtocolState::disc) {
            if (data) processRcvdFecDataFrame(frameType, frame.data, false);
            if (frameType == 0x30) addTagToDataAndSendToHost(frame.data, "ERR");
        }
        // A failed frame the IRS already ACKed must be ACKed again.
        if (!timeoutTriggered_) processRcvdArqFrame(frameType, frame);
    }
    if (fec && state_ != ProtocolState::fecSend) {
        setProtocolState(ProtocolState::disc);
        initializeConnection();
    }
}

void Modem::processRcvdFecDataFrame(int frameType, const std::vector<std::uint8_t>& data, bool ok) {
    if (ok) {
        if (frameType == lastFrameIdToHost_ && lastFecDataToHost_ && *lastFecDataToHost_ == data) {
            debug("[ARDOPprotocol.ProcessRcvdFECDataFrame] Same Frame ID: " + std::to_string(frameType) +
                      " and matching data, not passed to Host",
                  DebugGate::commandTrace);
            return;  // a repeat already passed to the host
        }
        if (!failedData_.empty() && lastFailedFrameId_ != frameType) {
            addTagToDataAndSendToHost(failedData_, "ERR");
            debug("[ARDOPprotocol.ProcessRcvdFECDataFrame] Pass failed frame ID=" + std::to_string(lastFailedFrameId_) +
                      " to Host (" + std::to_string(failedData_.size()) + " bytes)",
                  DebugGate::commandTrace);
            failedData_.clear();
            lastFailedFrameId_ = -1;
        }
        debug("[ARDOPprotocol.ProcessRcvdFECDataFrame] Add FEC Tag to data and send to Host", DebugGate::commandTrace);
        addTagToDataAndSendToHost(data, "FEC");
        lastFecDataToHost_ = data;
        lastFrameIdToHost_ = frameType;
        if (lastFailedFrameId_ == frameType) {
            failedData_.clear();
            lastFailedFrameId_ = -1;
        }
        return;
    }
    if (!failedData_.empty() && lastFailedFrameId_ >= 0 && lastFailedFrameId_ != frameType) {
        addTagToDataAndSendToHost(failedData_, "ERR");
        lastFrameIdToHost_ = lastFailedFrameId_;
        debug("[ARDOPprotocol.ProcessRcvdFECDataFrame] Pass failed data frame ID" + std::to_string(lastFailedFrameId_) +
                  " to Host (" + std::to_string(failedData_.size()) + " bytes)",
              DebugGate::commandTrace);
    }
    failedData_ = data;
    lastFailedFrameId_ = frameType;
}

void Modem::processUnconnectedConReqFrame(int frameType, const core::DecodedFrame& frame) {
    if (frameType < 0x31 || frameType > 0x38) return;
    const std::string display = " [" + std::string(core::frameName(static_cast<std::uint8_t>(frameType))) + ": " +
                                frame.caller + " > " + frame.target + "] ";
    if (display == lastConReqToHost_) return;  // suppresses repeats
    debug("[ARDOPprotocol.ProcessUnconnectedConReqFrame] Add ARQ Tag to data and send to Host", DebugGate::commandTrace);
    addTagToDataAndSendToHost(bytes(display), "ARQ");
    lastConReqToHost_ = display;
}

void Modem::processPingFrame(const core::DecodedFrame& frame) {
    if (state_ != ProtocolState::disc) {
        debug("[ProcessPingFrame] PING from " + frame.caller + " Ignored. Protocol State=" + std::string(displayName(state_)));
        return;
    }
    if (isCallToMe(frame.target) && settings_.enablePingAck && listen_) {
        const auto ack = core::encodePingAck(0x3D, frame.snDb, frame.quality);
        // EncodePingAck's strLastWavStream.
        const auto label = std::string(core::frameName(0x3D)) + "_" +
                           (frame.snDb >= 21 ? std::string("S:N> 20dB  Q=")
                                             : "S:N= " + std::to_string(frame.snDb) + "dB  Q=") +
                           std::to_string(frame.quality);
        sendFrame(modulate4Fsk(ack, settings_.leaderLength), label, 0);
        debug("[ProcessPingFrame] PING from " + frame.caller + ", S:N=" + std::to_string(frame.snDb) +
              ", Qual=" + std::to_string(frame.quality));
        host_.command("PINGREPLY");
    } else {
        host_.command("CANCELPENDING");
        debug("[ProcessPingFrame] PING from " + frame.caller + " To " + frame.target + " ... Ignored");
    }
}

}  // namespace ardop::protocol
