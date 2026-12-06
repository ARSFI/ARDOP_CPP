// Port of Globals.GenCRC16FrameType / CheckCRC16FrameType.  See crc.hpp.

#include "ardop/core/crc.hpp"

namespace ardop::core {

std::uint16_t crc16Register(std::span<const std::uint8_t> bytes) noexcept {
    constexpr std::uint32_t poly = 0x8810;  // upstream's intPoly
    std::uint32_t reg = 0xFFFF;
    for (const std::uint8_t byte : bytes) {
        for (int i = 7; i >= 0; --i) {
            const std::uint32_t bit = (byte >> i) & 1u;
            const bool msbSet = (reg & 0x8000u) != 0;
            reg = 0xFFFFu & ((reg << 1) + bit);
            if (msbSet) reg ^= poly;
        }
    }
    return static_cast<std::uint16_t>(reg);
}

void genCrc16FrameType(std::span<std::uint8_t> data, std::size_t start, std::size_t stop,
                       std::uint8_t frameType) noexcept {
    const std::uint16_t reg = crc16Register(data.subspan(start, stop - start + 1));
    data[stop + 1] = static_cast<std::uint8_t>(reg >> 8);
    data[stop + 2] = static_cast<std::uint8_t>((reg & 0xFFu) ^ frameType);
}

bool checkCrc16FrameType(std::span<const std::uint8_t> data, std::uint8_t frameType) noexcept {
    const std::uint16_t reg = crc16Register(data.first(data.size() - 2));
    return data[data.size() - 2] == static_cast<std::uint8_t>(reg >> 8) &&
           data[data.size() - 1] == static_cast<std::uint8_t>((reg & 0xFFu) ^ frameType);
}

}  // namespace ardop::core
