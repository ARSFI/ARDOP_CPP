// Port of ARDOPprotocol.vb's outbound queue (ARDOP_Win 1.0.2.9).

#include "ardop/protocol/outbound_queue.hpp"

#include <algorithm>

namespace ardop::protocol {

void OutboundQueue::add(std::span<const std::uint8_t> data) {
    if (data.empty()) return;
    queue_.insert(queue_.end(), data.begin(), data.end());
    // "BUFFER " & intDataToSend.ToString + bytARQDataBeingSent.Length: `+`
    // binds tighter than `&` and, with Option Strict Off, adds the string as
    // a number, so this is the sum.
    report(queued() + static_cast<int>(beingSent_.size()));
}

OutboundQueue::Bytes OutboundQueue::take(int length) {
    if (length <= 0) {
        beingSent_.clear();
        return {};
    }
    const auto n = std::min(static_cast<std::size_t>(length), queue_.size());
    Bytes data(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(n));
    queue_.erase(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(n));
    beingSent_ = data;
    report(queued() + static_cast<int>(beingSent_.size()));
    return data;
}

void OutboundQueue::restore(std::span<const std::uint8_t> data) {
    if (data.empty()) return;
    beingSent_.clear();
    queue_.insert(queue_.begin(), data.begin(), data.end());
    report(queued());
}

void OutboundQueue::clear() {
    purged_ = beingSent_;
    purged_.insert(purged_.end(), queue_.begin(), queue_.end());
    queue_.clear();
    beingSent_.clear();
    report(0);
}

void OutboundQueue::restorePurged() {
    if (purged_.empty()) return;
    const Bytes data = purged_;  // add() appends; purged_ itself is kept, as upstream
    add(data);
}

}  // namespace ardop::protocol
