// Helpers shared by the fuzz targets: taking values from the input in order.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ardop::fuzz {

/// Reads the fuzzer's input front to back; past the end it yields zeros and
/// empty spans, so a target never has to check lengths itself.
class Input {
public:
    Input(const std::uint8_t* data, std::size_t size) : rest_(data, size) {}

    [[nodiscard]] bool empty() const noexcept { return rest_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return rest_.size(); }

    std::uint8_t byte() noexcept {
        if (rest_.empty()) return 0;
        const auto b = rest_.front();
        rest_ = rest_.subspan(1);
        return b;
    }
    /// Up to `n` bytes (fewer at the end).
    std::span<const std::uint8_t> bytes(std::size_t n) noexcept {
        const auto taken = rest_.first(std::min(n, rest_.size()));
        rest_ = rest_.subspan(taken.size());
        return taken;
    }
    std::span<const std::uint8_t> remaining() noexcept { return bytes(rest_.size()); }

private:
    std::span<const std::uint8_t> rest_;
};

}  // namespace ardop::fuzz
