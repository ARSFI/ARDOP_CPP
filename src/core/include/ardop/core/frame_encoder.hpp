// Frame encoders: the byte-level half of EncodeModulate.vb (ARDOP_Win
// 1.0.2.9).  Each function returns the bytes handed to the modulator:
// frame type, frame type XOR session ID, then the frame body.
//
// std::nullopt wherever upstream logs an exception and returns Nothing (or
// would throw).  Upstream also returns a display name through a ByRef
// string; that belongs to the GUI and is not ported here.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ardop::core {

using EncodedFrame = std::vector<std::uint8_t>;

/// ARDOP_Win's session ID when not connected (ARQ ID frames, FEC): 0xFF.
inline constexpr std::uint8_t kUnconnectedSessionId = 0xFF;

/// EncodePSK_QAM: 4PSK, 8PSK and 16QAM data frames.  One RS block per
/// carrier (count byte, data padded with zeros, CRC16, rsLength parity).
/// std::nullopt for a non-data type, empty data, or more data than the
/// frame holds.
[[nodiscard]] std::optional<EncodedFrame> encodePskQam(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                                       std::uint8_t sessionId);

/// EncodeFSKData: 4FSK data frames.  The 600-byte 600 baud frame is sent as
/// three 200-byte blocks.  Data beyond the frame's capacity is dropped, as
/// upstream does.  std::nullopt for a non-data type or empty data.
[[nodiscard]] std::optional<EncodedFrame> encodeFskData(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                                        std::uint8_t sessionId);

/// The encoder ARDOPprotocol uses for a data frame type: EncodeFSKData for
/// 4FSK, EncodePSK_QAM otherwise.
[[nodiscard]] std::optional<EncodedFrame> encodeDataFrame(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                                          std::uint8_t sessionId);

/// Encode4FSKControl: BREAK, IDLE, DISC, END, ConRejBusy, ConRejBW and the
/// raw ACK/NAK range.  std::nullopt for any other type.
[[nodiscard]] std::optional<EncodedFrame> encodeControl(std::uint8_t frameType, std::uint8_t sessionId);

/// EncodeDATAACK / EncodeDATANAK: type 0xE0 / 0x00 plus max(0, CInt(Q / 2) - 19).
/// Upstream does not limit the result to 5 bits: a NAK above Q = 101 becomes
/// another frame type, and an ACK above Q = 101 overflows the byte
/// (OverflowException; std::nullopt here).  Quality never exceeds 100.
[[nodiscard]] std::optional<EncodedFrame> encodeDataAck(int quality, std::uint8_t sessionId);
[[nodiscard]] std::optional<EncodedFrame> encodeDataNak(int quality, std::uint8_t sessionId);

/// EncodeConACKwTiming: ConAck200..ConAck2000 (0x39-0x3C) with the received
/// leader length in 10 ms units, sent three times.
[[nodiscard]] std::optional<EncodedFrame> encodeConAckWithTiming(std::uint8_t frameType, int receivedLeaderMs,
                                                                 std::uint8_t sessionId);

/// EncodePingAck: 0x3D only.  S:N in the upper 5 bits (-10..20 dB, 21+ =
/// "> 20 dB"), quality in the lower 3, sent three times; session ID 0xFF.
[[nodiscard]] std::optional<EncodedFrame> encodePingAck(std::uint8_t frameType, int snDb, int quality);

/// EncodeARQConRequest: bandwidth "200M", "500M", "1000M", "2000M", "200F",
/// "500F", "1000F" or "2000F" (prefix match; only 200/500 are
/// case-insensitive, as upstream).  Session ID 0xFF, 4 RS parity bytes.
[[nodiscard]] std::optional<EncodedFrame> encodeConRequest(std::string_view myCallsign, std::string_view targetCallsign,
                                                           std::string_view bandwidth);

/// EncodePing (0x3E): like a connect request.
[[nodiscard]] std::optional<EncodedFrame> encodePing(std::string_view myCallsign, std::string_view targetCallsign);

/// Encode4FSKIDFrame (0x30): callsign and grid square (up to 8 characters,
/// padded with spaces; "" sends an empty grid).  Upstream returns Nothing
/// for a Nothing grid (its display name calls Trim on it), so there is no
/// "no grid" form.
[[nodiscard]] std::optional<EncodedFrame> encodeIdFrame(std::string_view myCallsign, std::string_view gridSquare);

}  // namespace ardop::core
