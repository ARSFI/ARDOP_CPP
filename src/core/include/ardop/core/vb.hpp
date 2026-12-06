// VB.NET numeric semantics needed to reproduce ARDOP_Win exactly.
//
// ARDOP_Win 1.0.2.9 is VB.NET (.NET Framework 3.5, x86) compiled with
// Option Strict Off, so a Double assigned to an Integer/Short/Byte is
// converted implicitly with CInt/CShort/CByte semantics: round to nearest,
// ties to EVEN (banker's rounding) - not truncation, not round-half-away.
// Every such site in the port must call one of these helpers so it is
// visible and greppable (`vb::`).  -Wconversion flags the ones we miss.
//
// Out-of-range conversions: VB throws OverflowException.  The port clamps
// instead (and maps NaN to 0) so hostile or corrupt audio cannot crash the
// modem; each place where upstream could actually throw is a deviation to
// record in docs/PORTING.md.
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>

namespace ardop::vb {

/// Math.Round(x) (MidpointRounding.ToEven) as a double.  Independent of the
/// current floating-point rounding mode.
[[nodiscard]] inline double round(double x) noexcept {
    if (!std::isfinite(x)) return x;
    const double nearest = std::round(x);  // ties away from zero
    if (std::fabs(x - std::trunc(x)) == 0.5) {
        // Exact tie: choose the even neighbour.
        return 2.0 * std::round(x / 2.0);
    }
    return nearest;
}

namespace detail {
template <typename Int>
[[nodiscard]] inline Int clampRounded(double rounded) noexcept {
    if (std::isnan(rounded)) return Int{0};
    if (rounded >= static_cast<double>(std::numeric_limits<Int>::max())) return std::numeric_limits<Int>::max();
    if (rounded <= static_cast<double>(std::numeric_limits<Int>::min())) return std::numeric_limits<Int>::min();
    return static_cast<Int>(rounded);
}
}  // namespace detail

/// CInt(Double) -> Integer (Int32).  Ties to even; clamps; NaN -> 0.
[[nodiscard]] inline std::int32_t cint(double x) noexcept { return detail::clampRounded<std::int32_t>(round(x)); }

/// CLng(Double) -> Long (Int64).  Ties to even; clamps; NaN -> 0.
[[nodiscard]] inline std::int64_t clng(double x) noexcept { return detail::clampRounded<std::int64_t>(round(x)); }

/// CShort(Double) -> Short (Int16).  Ties to even; clamps; NaN -> 0.
[[nodiscard]] inline std::int16_t cshort(double x) noexcept { return detail::clampRounded<std::int16_t>(round(x)); }

/// CByte(Double) -> Byte.  Ties to even; clamps to 0...255; NaN -> 0.
[[nodiscard]] inline std::uint8_t cbyte(double x) noexcept { return detail::clampRounded<std::uint8_t>(round(x)); }

/// Int(x): largest integer <= x (floor), as a double.  Not the same as CInt.
[[nodiscard]] inline double intPart(double x) noexcept { return std::floor(x); }

/// Fix(x): integer part toward zero (truncation), as a double.
[[nodiscard]] inline double fix(double x) noexcept { return std::trunc(x); }

/// a \ b on integers: quotient truncated toward zero (same as C++ `/`).
/// Precondition: b != 0 (VB throws DivideByZeroException).
[[nodiscard]] constexpr std::int64_t intDiv(std::int64_t a, std::int64_t b) noexcept { return a / b; }

/// a \ b on Doubles: VB first converts both operands to Long with banker's
/// rounding, then divides with truncation.  7.5 \ 2 = 8 \ 2 = 4.
/// Precondition: clng(b) != 0.
[[nodiscard]] inline std::int64_t intDiv(double a, double b) noexcept { return clng(a) / clng(b); }

/// a Mod b on Doubles: result has the sign of the dividend (std::fmod).
[[nodiscard]] inline double mod(double a, double b) noexcept { return std::fmod(a, b); }

}  // namespace ardop::vb
