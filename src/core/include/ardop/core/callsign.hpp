// Callsign and grid-square packing: port of Globals.vb (ARDOP_Win 1.0.2.9)
// CompressCallsign, CompressGridSquare, DeCompressCallsign,
// DeCompressGridSquare, ASCIIto6Bit, Bit6ToASCII and
// CheckValidCallsignSyntax.
//
// Eight characters of 6-bit ASCII (values 32..95) are packed into 6 bytes.
// A callsign is padded to 7 characters, then the SSID character: "0" for
// none, "1".."9" or "A".."Z" as is, and ":;<=>?" for -10 to -15.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ardop::core {

using Packed6 = std::array<std::uint8_t, 6>;

/// ASCIIto6Bit: the first 8 bytes of `ascii` (missing bytes count as 0).
[[nodiscard]] Packed6 asciiTo6Bit(std::span<const std::uint8_t> ascii) noexcept;

/// Bit6ToASCII: 8 characters in 32..95.
[[nodiscard]] std::array<std::uint8_t, 8> bit6ToAscii(const Packed6& packed) noexcept;

/// CompressCallsign.  std::nullopt where upstream throws (a numeric SSID
/// above 15, or a non-Latin-1 character).
[[nodiscard]] std::optional<Packed6> compressCallsign(std::string_view callsign);

/// CompressGridSquare: up to 8 characters; std::nullopt for longer
/// (upstream returns Nothing) or a non-Latin-1 character.
[[nodiscard]] std::optional<Packed6> compressGridSquare(std::string_view grid);

/// DeCompressCallsign.
[[nodiscard]] std::string decompressCallsign(const Packed6& packed);

/// DeCompressGridSquare.
[[nodiscard]] std::string decompressGridSquare(const Packed6& packed);

/// CheckValidCallsignSyntax: 3-7 characters [0-9A-Z] (case-insensitive),
/// optionally "-" and an SSID of 0-15 or a single letter other than G.
[[nodiscard]] bool isValidCallsignSyntax(std::string_view callsign);

}  // namespace ardop::core
