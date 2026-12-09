// LogStats (Globals.vb) and the statistics it reads: stcConnection,
// stcTuningStats (the receive front end's part in core::ReceiveStats, the
// protocol's link turnovers and gear shifts here) and stcQualityStats.
// ARDOP_Win 1.0.2.9.

#include <cmath>
#include <cstdio>
#include <string>

#include "ardop/core/version.hpp"
#include "ardop/protocol/modem.hpp"
#include "ardop/protocol/session_stats.hpp"
#include "text.hpp"

namespace ardop::protocol {

std::string vbFormatFixed(double value, int decimals, bool leadingZero) {
    if (std::isnan(value)) return "NaN";
    if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
    // The 15 significant digits .NET Framework formats from: d.dddddddddddddde+x.
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.14e", value);
    const bool negative = buf[0] == '-';
    const char* p = buf + (negative ? 1 : 0);
    std::string digits;
    digits += p[0];
    digits.append(p + 2, 14);
    const int exponent = std::atoi(p + 17);  // after "d.dddddddddddddde"
    // value = 0.<digits> * 10^(exponent + 1): the integer part is the first
    // `point` digits.
    int point = exponent + 1;
    if (point < 0) {
        digits.insert(0, static_cast<std::size_t>(-point), '0');
        point = 0;
    }
    const auto keep = static_cast<std::size_t>(point + decimals);
    if (digits.size() < keep) digits.append(keep - digits.size(), '0');
    const bool roundUp = digits.size() > keep && digits[keep] >= '5';
    digits.resize(keep);
    if (roundUp) {
        std::size_t i = keep;
        while (i > 0 && digits[i - 1] == '9') digits[--i] = '0';
        if (i == 0) {
            digits.insert(0, 1, '1');
            ++point;
        } else {
            ++digits[i - 1];
        }
    }
    std::string integer = digits.substr(0, static_cast<std::size_t>(point));
    const std::string fraction = digits.substr(static_cast<std::size_t>(point));
    integer.erase(0, std::min(integer.find_first_not_of('0'), integer.size()));
    if (integer.empty() && leadingZero) integer = "0";
    const bool zero = digits.find_first_not_of('0') == std::string::npos;
    std::string out = negative && !zero ? "-" : "";
    out += integer;
    if (decimals > 0) out += "." + fraction;
    return out;
}

void Modem::clearStats() {
    // ClearTuningStats and ClearQualityStats.
    receiver_.demodulator().stats() = {};
    linkTurnovers_ = shiftUps_ = shiftDowns_ = 0;
}

void Modem::logStats() {
    if (!sessionStatsSink_) return;
    const auto& c = connection_;
    if (text::trim(c.remoteCallsign).size() <= 2) return;  // only sessions that connected
    const auto& t = receiver_.demodulator().stats();
    using namespace std::chrono;
    const double minutes = duration<double, std::ratio<60>>(now() - c.sessionStart).count();
    const auto s = [](auto n) { return std::to_string(n); };

    SessionStats out;
    const auto line = [&out](std::string text, bool timeTag = false) { out.push_back({timeTag, std::move(text)}); };
    line(" ");
    line("******************** ARQ session stats with " + c.remoteCallsign + " (" + vbFormatFixed(minutes, 1) +
             " minutes) ****************************",
         true);
    const auto wall = wallClock_ ? wallClock_() : system_clock::now();
    if (lastPing_ && c.remoteCallsign == lastPing_->sender && wall - lastPing_->received < 60min) {
        const auto day = floor<days>(lastPing_->received);
        const hh_mm_ss hms{floor<seconds>(lastPing_->received - day)};
        char at[16];
        std::snprintf(at, sizeof at, "%02d:%02d:%02d", static_cast<int>(hms.hours().count()),
                      static_cast<int>(hms.minutes().count()), static_cast<int>(hms.seconds().count()));
        line("     Last PING from " + lastPing_->sender + " @ " + at + "   S:N=" + s(lastPing_->snDb) +
             "dB, Quality=" + s(lastPing_->quality));
    }
    // Upstream names itself: "ARDOP_Win Virtual TNC Ver: 1.0.2.9".
    line("     Session Bandwidth=" + s(c.sessionBw) + " Hz   Measured Round Trip=" + s(c.measuredRtMs) +
         " ms   ARDOP_CPP Virtual TNC Ver: " + std::string(kVersion));
    line("     Con Request S:N=" + s(t.conReqSn) + " dB,  Con Req Quality=" + s(t.conReqQuality));
    line("    Leader Timing: Received Leader from Remote (ms):" + s(c.receivedLeaderLen) +
         " ms   Remote Reported My Leader (ms):" + s(c.reportedLeaderLen) + " ms");
    line("     LeaderDetects=" + s(t.leaderDetects) + "   AvgLeader S:N(3KHz noise BW)=" +
         vbFormatFixed(t.leaderSnAvg - 23.8, 1, false) + "dB  LeaderSyncs=" + s(t.leaderSyncs));
    line("     FrameSyncs=" + s(t.frameSyncs) + "   Good Frame Type Decodes=" + s(t.goodFrameTypes) +
         "  Failed Frame Type Decodes =" + s(t.failedFrameTypes));
    line("     Avg Frame Type decode distance=" + vbFormatFixed(t.avgDecodeDistance, 3) + " over " +
         s(t.decodeDistanceCount) + " decodes");
    line("     Total Bytes Sent=" + s(c.bytesSent) + "    Total Bytes Received=" + s(c.bytesReceived) +
         "     Session Throughput=" + vbFormatFixed((c.bytesSent + c.bytesReceived) / minutes, 0) + " bytes/min");
    line(" ");
    line("  Received Frame Quality:");
    const auto quality = [&](const char* name, int sum, int count) {
        if (count > 0)
            line(std::string("     Avg ") + name + " Quality=" + vbFormatFixed(static_cast<double>(sum) / count, 0, false) +
                 "  on " + s(count) + " frames");
    };
    quality("4FSK ", t.fsk4Quality, t.fsk4QualityCount);
    quality("4PSK ", t.pskQuality[0], t.pskQualityCount[0]);
    quality("8PSK ", t.pskQuality[1], t.pskQualityCount[1]);
    quality("16QAM", t.qamQuality, t.qamQualityCount);
    line(" ");
    line("  " + c.localCallsign + " Local Details:  Squelch Threshold=" + s(settings_.squelch) +
         "  BusyDet Threshold=" + s(settings_.busyDet) + "  Mode Shift UPs=" + s(shiftUps_) +
         "   Mode Shift DOWNs=" + s(shiftDowns_) + "  Link Turnovers=" + s(linkTurnovers_));
    line("*******************************************************************************************", true);
    sessionStatsSink_(out);
}

}  // namespace ardop::protocol
