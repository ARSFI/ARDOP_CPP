#include <doctest/doctest.h>

#include <cstdint>
#include <limits>

#include "ardop/core/vb.hpp"

using namespace ardop;

TEST_CASE("CInt rounds ties to even, like VB.NET") {
    CHECK(vb::cint(0.5) == 0);
    CHECK(vb::cint(1.5) == 2);
    CHECK(vb::cint(2.5) == 2);
    CHECK(vb::cint(3.5) == 4);
    CHECK(vb::cint(-0.5) == 0);
    CHECK(vb::cint(-1.5) == -2);
    CHECK(vb::cint(-2.5) == -2);
    CHECK(vb::cint(2.4999999) == 2);
    CHECK(vb::cint(2.5000001) == 3);
    CHECK(vb::cint(-7.6) == -8);
}

TEST_CASE("CInt clamps where VB would throw, and maps NaN to 0") {
    constexpr auto max = std::numeric_limits<std::int32_t>::max();
    constexpr auto min = std::numeric_limits<std::int32_t>::min();
    CHECK(vb::cint(1e12) == max);
    CHECK(vb::cint(-1e12) == min);
    CHECK(vb::cint(std::numeric_limits<double>::infinity()) == max);
    CHECK(vb::cint(-std::numeric_limits<double>::infinity()) == min);
    CHECK(vb::cint(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(vb::cint(2147483646.5) == 2147483646);
}

TEST_CASE("CShort, CByte and CLng") {
    CHECK(vb::cshort(32767.4) == 32767);
    CHECK(vb::cshort(40000.0) == 32767);
    CHECK(vb::cshort(-40000.0) == -32768);
    CHECK(vb::cshort(-2.5) == -2);
    CHECK(vb::cbyte(254.5) == 254);
    CHECK(vb::cbyte(255.5) == 255);
    CHECK(vb::cbyte(-1.0) == 0);
    CHECK(vb::clng(4503599627370495.5) == 4503599627370496);  // 2^52 - 0.5 -> even
    CHECK(vb::clng(1e30) == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("Math.Round is independent of halfway direction") {
    CHECK(vb::round(0.5) == 0.0);
    CHECK(vb::round(1.5) == 2.0);
    CHECK(vb::round(-1.5) == -2.0);
    CHECK(vb::round(2.6) == 3.0);
    CHECK(vb::round(1e300) == 1e300);
}

TEST_CASE("Int, Fix, integer division and Mod") {
    CHECK(vb::intPart(-2.5) == -3.0);
    CHECK(vb::fix(-2.5) == -2.0);
    CHECK(vb::intDiv(std::int64_t{-7}, std::int64_t{2}) == -3);
    CHECK(vb::intDiv(7.5, 2.0) == 4);   // CLng(7.5) = 8
    CHECK(vb::intDiv(6.5, 2.0) == 3);   // CLng(6.5) = 6
    CHECK(vb::mod(-7.0, 3.0) == -1.0);
    CHECK(vb::mod(7.0, -3.0) == 1.0);
}
