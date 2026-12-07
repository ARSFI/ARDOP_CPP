// Modulators and transmit filters: the audio half of EncodeModulate.vb
// (ARDOP_Win 1.0.2.9).  Turns the bytes from frame_encoder.hpp into 12 kHz
// samples: two-tone leader with sync, the 50 baud 4FSK frame type (10
// symbols with parity), the body (4FSK 50/100/600 baud, 4PSK, 8PSK or
// 16QAM, 1-8 carriers), one trailer symbol per 10 ms of trailer (plus one),
// then the frequency-sampling transmit filter for the bandwidth.
//
// Bit-exact with upstream: every place where VB stores a Double into an
// Integer (Option Strict Off) rounds ties-to-even through ardop::vb.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ardop::core {

using Samples = std::vector<std::int32_t>;

struct ModulationTiming {
    int leaderMs = 240;  // MCB.LeaderLength (or the caller's intLeaderLen)
    int trailerMs = 0;   // MCB.TrailerLength
};

class Modulator {
public:
    Modulator();

    /// Mod4FSKData: 50 and 100 baud single-carrier 4FSK data frames and every
    /// control/special frame (ACK, NAK, BREAK, ID, ConReq, ConAck, Ping...).
    [[nodiscard]] std::optional<Samples> mod4FskData(std::span<const std::uint8_t> encoded,
                                                     const ModulationTiming& timing) const;
    /// Mod4FSK600BdData: 4FSK.2000.600 and 600S.
    [[nodiscard]] std::optional<Samples> mod4Fsk600BdData(std::span<const std::uint8_t> encoded,
                                                          const ModulationTiming& timing) const;
    /// ModPSK: 4PSK and 8PSK, 1/2/4/8 carriers.
    [[nodiscard]] std::optional<Samples> modPsk(std::span<const std::uint8_t> encoded,
                                                const ModulationTiming& timing) const;
    /// ModQAM: 16QAM, 1/2/4/8 carriers.
    [[nodiscard]] std::optional<Samples> modQam(std::span<const std::uint8_t> encoded,
                                                const ModulationTiming& timing) const;

    /// The modulator ARDOPprotocol picks for encoded[0]: 600 baud 4FSK,
    /// other 4FSK, 16QAM or PSK.
    [[nodiscard]] std::optional<Samples> modulate(std::span<const std::uint8_t> encoded,
                                                  const ModulationTiming& timing) const;

    /// CWID: phase-continuous FSK Morse of `id` (any "-SSID" dropped):
    /// 1609.375 Hz for marks, 1390.625 Hz for spaces, 768-sample dots, a
    /// six-dot space lead-in, unfiltered.  Characters outside A-Z, 0-9, "-"
    /// and "/" send six dots of space.
    [[nodiscard]] Samples cwId(std::string_view id) const;

    /// ModTwoToneTest: 5 s of the 50 baud two-tone leader, unfiltered.
    [[nodiscard]] Samples twoToneTest() const;

    enum class Filter { Bw200, Bw500, Bw1000, Bw2000 };
    /// FSXmtFilter*_1500Hz, including AddTrailer (which runs first).
    [[nodiscard]] Samples transmitFilter(Filter filter, Samples samples, int trailerMs) const;

    /// int50BaudTwoToneLeaderTemplate: one symbol of the two-tone leader,
    /// which the receiver's envelope correlator also uses.
    [[nodiscard]] std::span<const std::int32_t, 240> leaderTemplate() const noexcept { return leaderTemplate_; }

private:
    Samples leaderWithSync(int symbols) const;
    void appendFrameType(Samples& out, std::size_t& ptr, std::span<const std::uint8_t> encoded) const;
    void addTrailer(Samples& samples, int trailerMs) const;

    std::array<std::int32_t, 240> leaderTemplate_{};          // int50BaudTwoToneLeaderTemplate
    std::array<std::array<std::array<std::int32_t, 120>, 4>, 9> psk100_{};  // intPSK100bdCarTemplate
    std::array<std::array<std::int32_t, 240>, 4> fsk50_{};   // intFSK50bdCarTemplate
    std::array<std::array<std::int32_t, 120>, 20> fsk100_{};  // intFSK100bdCarTemplate
    std::array<std::array<std::int32_t, 20>, 4> fsk600_{};    // intFSK600bdCarTemplate
};

}  // namespace ardop::core
