// CRC-16 used in data frames: port of Globals.GenCRC16FrameType and
// Globals.CheckCRC16FrameType (ARDOP_Win 1.0.2.9).
//
// Upstream's bitwise "CRC-16-CCITT": register initialised to 0xFFFF, each
// data bit shifted in at the LSB, then XORed with 0x8810 when the bit
// shifted out was set.  That is not the textbook CCITT CRC, so it is ported
// as is.  The low CRC byte is XORed with the frame type, so a block cannot
// pass the CRC under the wrong frame type.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace ardop::core {

/// The 16-bit register after shifting in `bytes` (MSB first).
[[nodiscard]] std::uint16_t crc16Register(std::span<const std::uint8_t> bytes) noexcept;

/// GenCRC16FrameType(Data, start, stop, frameType): CRC over data[start..stop]
/// (inclusive), written to data[stop + 1] (high byte) and data[stop + 2]
/// (low byte XOR frameType).  Precondition: stop + 2 < data.size().
void genCrc16FrameType(std::span<std::uint8_t> data, std::size_t start, std::size_t stop,
                       std::uint8_t frameType = 0) noexcept;

/// CheckCRC16FrameType(Data, frameType): true if the last two bytes are the
/// CRC of the rest.  Precondition: data.size() >= 2.
[[nodiscard]] bool checkCrc16FrameType(std::span<const std::uint8_t> data, std::uint8_t frameType = 0) noexcept;

/// GenCRC8: the 8-bit register (polynomial 0xC6, initialised to 0xFF)
/// after shifting in `bytes`, MSB first, with no augmentation.
[[nodiscard]] std::uint8_t crc8Register(std::span<const std::uint8_t> bytes) noexcept;

/// Globals.GenerateSessionID: GenCRC8 of the two callsigns, upper-cased,
/// trimmed and concatenated (caller first); 0xFF (reserved for FEC) maps
/// to 0.
[[nodiscard]] std::uint8_t generateSessionId(std::string_view callingCallsign,
                                             std::string_view targetCallsign);

}  // namespace ardop::core
