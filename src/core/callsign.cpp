// Port of the callsign/grid-square helpers in Globals.vb.  See callsign.hpp.
//
// Strings are ASCII.  Upstream works on .NET strings and Asc(); a byte
// >= 0x80 has no defined meaning here, so compress* reject it.

#include "ardop/core/callsign.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

bool isSpace(char c) noexcept { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}

std::string padRight(std::string_view s, std::size_t width) {
    std::string out(s);
    if (out.size() < width) out.append(width - out.size(), ' ');
    return out;
}

bool isAscii(std::string_view s) noexcept {
    return std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// Microsoft.VisualBasic IsNumeric + CInt for the forms a callsign SSID can
// take: optional sign, digits, optional fraction, surrounding white space.
// (Upstream also accepts &H hex, exponents, thousands separators and
// currency symbols; see docs/PORTING.md.)
std::optional<double> vbNumeric(std::string_view s) noexcept {
    s = trim(s);
    if (s.empty()) return std::nullopt;
    std::size_t i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool digits = false;
    bool point = false;
    for (; i < s.size(); ++i) {
        if (s[i] >= '0' && s[i] <= '9') {
            digits = true;
        } else if (s[i] == '.' && !point) {
            point = true;
        } else {
            return std::nullopt;
        }
    }
    if (!digits) return std::nullopt;
    return std::strtod(std::string(s).c_str(), nullptr);
}

std::optional<Packed6> pack(std::string_view text) {
    if (text.size() < 8 || !isAscii(text)) return std::nullopt;  // upstream: IndexOutOfRange
    std::array<std::uint8_t, 8> bytes{};
    std::copy_n(text.begin(), 8, bytes.begin());
    return asciiTo6Bit(bytes);
}

std::string asString(std::span<const std::uint8_t> bytes) {
    // GetString: bytes are appended unless 0 (never 0 here: values are 32..95).
    std::string out;
    for (const std::uint8_t b : bytes)
        if (b != 0) out.push_back(static_cast<char>(b));
    return out;
}

}  // namespace

Packed6 asciiTo6Bit(std::span<const std::uint8_t> ascii) noexcept {
    auto at = [&ascii](std::size_t i) -> std::int64_t { return i < ascii.size() ? ascii[i] : 0; };
    Packed6 out{};
    for (std::size_t half = 0; half < 2; ++half) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i < 4; ++i) sum = 64 * sum + at(4 * half + i) - 32;
        for (int j = 0; j < 3; ++j) {
            const std::int64_t div = std::int64_t{1} << (8 * (2 - j));
            out[3 * half + static_cast<std::size_t>(j)] = static_cast<std::uint8_t>((sum & (255 * div)) / div);
        }
    }
    return out;
}

std::array<std::uint8_t, 8> bit6ToAscii(const Packed6& packed) noexcept {
    std::array<std::uint8_t, 8> out{};
    std::int64_t sum = 0;  // upstream does not reset it between halves; the masks make that harmless
    for (std::size_t half = 0; half < 2; ++half) {
        for (std::size_t i = 0; i < 3; ++i) sum = 256 * sum + packed[3 * half + i];
        for (int j = 0; j < 4; ++j) {
            const std::int64_t div = std::int64_t{1} << (6 * (3 - j));
            out[4 * half + static_cast<std::size_t>(j)] = static_cast<std::uint8_t>(32 + (sum & (63 * div)) / div);
        }
    }
    return out;
}

std::optional<Packed6> compressCallsign(std::string_view callsign) {
    const std::size_t dash = callsign.find('-');
    if (dash == std::string_view::npos) return pack(upper(padRight(callsign, 7)) + "0");

    const std::string_view ssid = callsign.substr(dash + 1);
    std::string text = upper(padRight(upper(callsign.substr(0, dash)), 7));
    const std::optional<double> number = vbNumeric(ssid);
    if (number && vb::cint(*number) >= 10) {
        const std::int32_t n = vb::cint(*number);
        if (n > 15) return std::nullopt;  // upstream: Substring out of range
        text.push_back(":;<=>?"[n - 10]);
    } else {
        text += upper(trim(ssid));
    }
    return pack(text);
}

std::optional<Packed6> compressGridSquare(std::string_view grid) {
    if (grid.size() > 8) return std::nullopt;
    return pack(upper(padRight(grid, 8)));
}

std::string decompressCallsign(const Packed6& packed) {
    const auto chars = bit6ToAscii(packed);
    const std::string text = asString(chars);
    const std::string call(trim(std::string_view(text).substr(0, 7)));
    if (chars[7] == '0') return call;
    if (chars[7] >= 58 && chars[7] <= 63) return call + "-" + std::to_string(chars[7] - 48);
    return call + "-" + text.substr(text.size() - 1);
}

std::string decompressGridSquare(const Packed6& packed) {
    const auto chars = bit6ToAscii(packed);
    return std::string(trim(asString(chars)));
}

bool isValidCallsignSyntax(std::string_view callsign) {
    static constexpr std::string_view valid = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const std::string test = upper(trim(callsign));
    const std::size_t dash = test.find('-');
    if (dash == std::string::npos) {
        if (test.size() > 7 || test.size() < 3) return false;
        return std::all_of(test.begin(), test.end(), [](char c) { return valid.find(c) != std::string_view::npos; });
    }
    // Upstream checks only the length of the part before the dash.
    const std::string_view callNoSsid = trim(std::string_view(test).substr(0, dash));
    if (callNoSsid.size() > 7 || callNoSsid.size() < 3) return false;
    const std::string_view ssid = trim(std::string_view(test).substr(dash + 1));
    if (const std::optional<double> number = vbNumeric(ssid)) {
        const double n = vb::round(*number);
        return n >= 0 && n <= 15;
    }
    if (ssid.size() != 1) return false;
    return std::string_view("ABCDEFHIJKLMNOPQRSTUVWXYZ").find(ssid) != std::string_view::npos;  // no G, as upstream
}

}  // namespace ardop::core
