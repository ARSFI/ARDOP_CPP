// Frame-type catalogue: port of FrameInfo.vb (ARDOP_Win 1.0.2.9, bc11cb3).
//
// Every classic frame is identified by one byte.  This header answers what
// FrameInfo.vb answers: the name, modulation, carriers, baud, data and
// Reed-Solomon lengths, the validity sets used by the minimum-distance
// frame-type decoder, and the ARQ gear-shift tables.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ardop::core {

enum class Modulation : std::uint8_t { FSK4, PSK4, PSK8, QAM16 };

/// Upstream's strMod string for a modulation: "4FSK", "4PSK", "8PSK", "16QAM".
[[nodiscard]] std::string_view modulationName(Modulation mod) noexcept;

/// FrameInfo.FrameInfo(): the parameters of one frame type.
struct FrameParameters {
    bool odd = false;          // blnOdd: low bit of the type
    int numCarriers = 0;       // intNumCar
    Modulation modulation = Modulation::FSK4;
    int baud = 0;              // intBaud
    int dataLength = 0;        // intDataLen, per carrier (600-byte frame: total)
    int rsLength = 0;          // intRSLen, per carrier (600-byte frame: total)
    std::string_view name;     // strType: DataNAK / DataACK for the 5-bit quality ranges
};

/// FrameInfo.FrameInfo(); std::nullopt where upstream logs and returns False.
[[nodiscard]] std::optional<FrameParameters> frameParameters(std::uint8_t frameType) noexcept;

/// FrameInfo.Name(): 0x00-0x1F are "DataNAK", 0xE0-0xFF "DataACK", unassigned
/// types an empty view (upstream's Nothing).
[[nodiscard]] std::string_view frameName(std::uint8_t frameType) noexcept;

/// FrameInfo.FrameCode(): the type for a name, or 0 (DataNAK) when unknown,
/// as upstream returns.
[[nodiscard]] std::uint8_t frameCode(std::string_view name) noexcept;

[[nodiscard]] bool isValidFrameType(std::uint8_t frameType) noexcept;
[[nodiscard]] bool isValidIssFrameType(std::uint8_t frameType) noexcept;
[[nodiscard]] bool isShortControlFrame(std::uint8_t frameType) noexcept;
/// FrameInfo.IsDataFrame(): the name ends in ".E" or ".O".
[[nodiscard]] bool isDataFrame(std::uint8_t frameType) noexcept;

/// FrameInfo.bytValidFrameTypes / bytValidISSFrameTypes, ascending.
[[nodiscard]] std::span<const std::uint8_t> validFrameTypes() noexcept;
[[nodiscard]] std::span<const std::uint8_t> validIssFrameTypes() noexcept;

/// FrameInfo.ComputeTypeParity(): the 2-bit parity symbol sent with the type.
[[nodiscard]] std::uint8_t computeTypeParity(std::uint8_t frameType) noexcept;

/// FrameInfo.SamplesToComplete: 12 kHz samples needed after the frame type
/// (+0.5 % for clock offsets); 0 for short control frames, -1 if unknown.
[[nodiscard]] int samplesToComplete(std::uint8_t frameType) noexcept;

/// FrameInfo.GetDataModes(): even data types by ARQ bandwidth, most robust
/// first.  At 2000 Hz the set depends on the tuning range (0 = FM, which
/// adds the 600 baud modes).  Empty for an unsupported bandwidth.
[[nodiscard]] std::span<const std::uint8_t> dataModes(int bandwidthHz, int tuningRange) noexcept;

/// FrameInfo.GetShiftUpThresholds(), parallel to dataModes().
[[nodiscard]] std::span<const std::uint8_t> shiftUpThresholds(int bandwidthHz, int tuningRange) noexcept;

/// FrameInfo.GetAllDataModes(): the 18 data mode names without ".E"/".O".
[[nodiscard]] std::span<const std::string_view> allDataModes() noexcept;

}  // namespace ardop::core
