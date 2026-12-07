// Weak-signal thresholds: every classic frame through the channel simulator
// at a range of S:N, decoded by this port's receiver, measured the way
// SwiftARDOP measured its table (SwiftARDOP PORTING.md, "Weak-signal
// measurements"; Tools/SwiftARDOPTools/Scripts/ardopcf_channel.py):
//
//  - the frame with a 240 ms leader and 0.5 s of digital silence each side,
//    through apply() (upstream's Channel.vb pink noise, 0-3 kHz, plus any
//    offset, clock error or fading) with seeds 1..tries;
//  - decoded by a fresh FrameReceiver (an unconnected FEC receiver, or one
//    connected on session 0x5A for the frames that carry a session ID);
//  - a try counts when the frame decodes with the type and content sent;
//  - threshold = the lowest S:N, in 2 dB steps, at which at least 4 of 5
//    tries decode, there and at every higher step (upstream's criterion in
//    GetShiftUpThresholds).
//
// Test-only (tools/channel); never linked into the TNC.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ardop/channel/channel.hpp"
#include "ardop/core/demodulator.hpp"
#include "ardop/core/modulator.hpp"

namespace ardop::channel::thresholds {

/// One frame to measure.
struct Case {
    std::string name;            // SwiftARDOP's label: "4PSK.500.100.E", "ConReq500M", "DataACK"
    core::Samples transmission;  // modulated, with silence either side
    core::FrameTypeContext context;
    std::function<bool(int frameType, const core::DecodedFrame&)> accept;
};

/// SwiftARDOP's set: the 36 classic data frames (FEC session 0xFF, a fixed
/// payload) and the 14 control frames it measured.
[[nodiscard]] std::vector<Case> classicCases(const core::Modulator& modulator);

/// One try: true when the frame decodes.  `channel.snDb` and `.seed` are set
/// per try by the caller.
[[nodiscard]] bool decodes(const Case& c, const ChannelSettings& channel, const core::ReceiveSettings& receive = {});

/// S:N steps from `high` down to `low` in 2 dB steps (SwiftARDOP: +30..-14).
struct Sweep {
    int low = -14;
    int high = 30;
    int tries = 5;
    ChannelSettings channel;  // offset, clock error, fading; snDb and seed ignored
    core::ReceiveSettings receive;
};

/// Decodes per S:N step.
using Counts = std::map<int, int>;

/// Every step of the sweep for one case, from the top down.  With
/// `stopEarly`, stops below the first step that fails the 4-of-5 rule (the
/// threshold cannot go lower), counting the steps not run as zero.
[[nodiscard]] Counts measure(const Case& c, const Sweep& sweep, bool stopEarly = true);

/// Upstream's criterion; std::nullopt when even the top step fails.
[[nodiscard]] std::optional<int> threshold(const Counts& counts, int tries);

/// A row of SwiftARDOP's table (its own receiver, Swift transmissions, no
/// offset or fading; 2026-11-17).  Where the table gives two values or a
/// range (E/O frames, or "+6-8 dB") they are `low` and `high`.
struct Reference {
    int low;
    int high;
    /// Set where SwiftARDOP's figure relies on a change of its own that this
    /// port does not make (it then says which); not a conformance bound.
    const char* swiftOnly = nullptr;
};
/// The SwiftARDOP threshold for a case name, if the table has it.
[[nodiscard]] std::optional<Reference> swiftArdop(const std::string& caseName);

}  // namespace ardop::channel::thresholds
