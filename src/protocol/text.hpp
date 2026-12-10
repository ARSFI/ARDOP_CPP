// Small string helpers for the protocol sources (VB's ToUpper, Trim and
// GetBytes on ASCII text).  Internal: not part of the public headers.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace ardop::protocol::text {

inline std::string upper(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

inline std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(' ');
    if (b == std::string_view::npos) return {};
    return std::string(s.substr(b, s.find_last_not_of(' ') - b + 1));
}

inline std::vector<std::uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }

/// VB Format(x, "X"): upper-case hexadecimal, no leading zeros.
inline std::string hex(unsigned value) {
    char out[16];
    std::snprintf(out, sizeof out, "%X", value);
    return out;
}

/// Boolean.ToString: "True" or "False".
inline std::string_view boolText(bool b) { return b ? "True" : "False"; }

}  // namespace ardop::protocol::text
