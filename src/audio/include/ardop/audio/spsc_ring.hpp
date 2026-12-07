// A lock-free single-producer, single-consumer ring of samples: the only
// thing a device callback touches.  Fixed capacity, no allocation after
// construction; push/pop never block.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <span>
#include <vector>

namespace ardop::audio {

template <typename T>
class SpscRing {
public:
    /// Capacity rounded up to a power of two.
    explicit SpscRing(std::size_t capacity) {
        std::size_t c = 1;
        while (c < capacity) c <<= 1;
        buffer_.resize(c);
        mask_ = c - 1;
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return buffer_.size(); }
    /// Readable now (exact for the consumer, a lower bound for the producer).
    [[nodiscard]] std::size_t size() const noexcept {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::size_t space() const noexcept { return capacity() - size(); }

    /// Producer: copy in as much as fits; returns how much.
    std::size_t push(std::span<const T> in) noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        const auto tail = tail_.load(std::memory_order_acquire);
        const auto n = std::min(in.size(), capacity() - (head - tail));
        for (std::size_t i = 0; i < n; ++i) buffer_[(head + i) & mask_] = in[i];
        head_.store(head + n, std::memory_order_release);
        return n;
    }

    /// Consumer: copy out up to `out.size()`; returns how much.
    std::size_t pop(std::span<T> out) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        const auto head = head_.load(std::memory_order_acquire);
        const auto n = std::min(out.size(), head - tail);
        for (std::size_t i = 0; i < n; ++i) out[i] = buffer_[(tail + i) & mask_];
        tail_.store(tail + n, std::memory_order_release);
        return n;
    }

    /// Consumer: drop everything readable.
    void clear() noexcept { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }

private:
    std::vector<T> buffer_;
    std::size_t mask_ = 0;
    alignas(64) std::atomic<std::size_t> head_{0};  // written by the producer
    alignas(64) std::atomic<std::size_t> tail_{0};  // written by the consumer
};

}  // namespace ardop::audio
