// Port of Globals.GenCRC16FrameType / CheckCRC16FrameType.  See crc.hpp.

#include "ardop/core/crc.hpp"

#include <cctype>
#include <string>
#include <vector>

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

std::uint8_t crc8Register(std::span<const std::uint8_t> bytes) noexcept {
    constexpr std::uint32_t poly = 0xC6;  // x^8 + x^7 + x^3 + x^2 + 1
    std::uint32_t reg = 0xFF;
    for (const std::uint8_t byte : bytes) {
        for (int i = 7; i >= 0; --i) {
            const std::uint32_t bit = (byte >> i) & 1u;
            const bool msbSet = (reg & 0x80u) != 0;
            reg = 0xFFu & ((reg << 1) + bit);
            if (msbSet) reg ^= poly;
        }
    }
    return static_cast<std::uint8_t>(reg);
}

namespace {

std::string upperTrimmed(std::string_view s) {
    const auto b = s.find_first_not_of(' ');
    if (b == std::string_view::npos) return {};
    std::string out(s.substr(b, s.find_last_not_of(' ') - b + 1));
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

std::uint8_t generateSessionId(std::string_view callingCallsign, std::string_view targetCallsign) {
    const std::string text = upperTrimmed(callingCallsign) + upperTrimmed(targetCallsign);
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    const std::uint8_t id = crc8Register(bytes);
    return id == 0xFF ? 0 : id;
}

}  // namespace ardop::core
